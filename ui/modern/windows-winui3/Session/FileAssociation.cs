// The file association of the .loomora extension for the current user (FR-014, research D6).
// The application is unpackaged, so it has no manifest-based association: the registration is the
// per-user classes under HKCU\Software\Classes, written only by the explicit "Register .loomora
// files" command of Settings, never at start-up and never silently. Check only reads.
//
//   HKCU\Software\Classes\.loomora                          (default) = Loomora.Project
//                                                           Content Type = application/vnd.loomora+zip
//   HKCU\Software\Classes\Loomora.Project                   (default) = Loomora project
//   HKCU\Software\Classes\Loomora.Project\shell\open\command (default) = "<this exe>" "%1"
//
// Windows may still prefer another application the person chose (the UserChoice key of the
// extension): Check reports it, and the person changes it in Settings > Apps > Default apps.
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Security;
using Microsoft.Win32;

namespace Loomora.WinUI.Session;

internal enum AssociationState
{
    NotRegistered,   // no registration of the extension for this user
    Registered,      // .loomora opens with this program
    OtherProgram,    // registered, but to another program or another copy of this one
    OverriddenByUser // registered for this program, but Windows opens the files with an application the person chose
}

internal static partial class FileAssociation
{
    internal const string Extension = ".loomora";
    internal const string MimeType = "application/vnd.loomora+zip";
    internal const string ProgId = "Loomora.Project";
    internal const string Description = "Loomora project";

    private const string ClassesRoot = @"Software\Classes";
    private const string UserChoiceKey =
        @"Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.loomora\UserChoice";

    [LibraryImport("shell32.dll")]
    private static partial void SHChangeNotify(int eventId, uint flags, nint item1, nint item2);

    private const int ShcneAssocChanged = 0x08000000;
    private const uint ShcnfIdList = 0;

    // The open command: this executable and the file name in quotes.
    internal static string OpenCommand(string exePath) => "\"" + exePath + "\" \"%1\"";

    private static string? CurrentExe() => Environment.ProcessPath;

    // Reads the registration of the current user; writes nothing. Never throws: a key that cannot be
    // read counts as absent.
    public static AssociationState Check() => Check(CurrentExe());

    internal static AssociationState Check(string? exePath)
    {
        try
        {
            using RegistryKey? classes = Registry.CurrentUser.OpenSubKey(ClassesRoot);
            using RegistryKey? extension = classes?.OpenSubKey(Extension);
            if (extension == null)
                return AssociationState.NotRegistered;
            string? progId = extension.GetValue(null) as string;
            if (string.IsNullOrEmpty(progId))
                return AssociationState.NotRegistered;
            using RegistryKey? command = classes!.OpenSubKey(progId + @"\shell\open\command");
            string? registered = command?.GetValue(null) as string;
            if (progId != ProgId || exePath == null ||
                !string.Equals(registered, OpenCommand(exePath), StringComparison.OrdinalIgnoreCase))
                return AssociationState.OtherProgram;
            using RegistryKey? choice = Registry.CurrentUser.OpenSubKey(UserChoiceKey);
            string? chosen = choice?.GetValue("ProgId") as string;
            return !string.IsNullOrEmpty(chosen) && chosen != ProgId
                ? AssociationState.OverriddenByUser
                : AssociationState.Registered;
        }
        catch (Exception e) when (e is SecurityException || e is UnauthorizedAccessException || e is IOException)
        {
            return AssociationState.NotRegistered;
        }
    }

    // The sentence the Settings page shows for a state.
    public static string Describe(AssociationState state) => state switch
    {
        AssociationState.Registered => "Registered: .loomora files open with this program.",
        AssociationState.OtherProgram =>
            "Registered for another program or another copy of this one. Use the button to open them with this program.",
        AssociationState.OverriddenByUser =>
            "Registered, but Windows opens .loomora files with the application you chose. " +
            "Change it in Settings > Apps > Default apps.",
        _ => "Not registered: .loomora files do not open with this program yet.",
    };

    // Writes the per-user registration for this executable. Returns null on success, else the reason
    // (nothing is left half written that matters: every value is rewritten by the next call).
    public static string? Register() => Register(CurrentExe());

    internal static string? Register(string? exePath)
    {
        if (string.IsNullOrEmpty(exePath))
            return "The path of this program is not known.";
        try
        {
            using RegistryKey classes = Registry.CurrentUser.CreateSubKey(ClassesRoot, true);
            using (RegistryKey extension = classes.CreateSubKey(Extension, true))
            {
                extension.SetValue(null, ProgId);
                extension.SetValue("Content Type", MimeType);
            }
            using (RegistryKey progId = classes.CreateSubKey(ProgId, true))
                progId.SetValue(null, Description);
            using (RegistryKey command = classes.CreateSubKey(ProgId + @"\shell\open\command", true))
                command.SetValue(null, OpenCommand(exePath));
            SHChangeNotify(ShcneAssocChanged, ShcnfIdList, 0, 0);
            return null;
        }
        catch (Exception e) when (e is SecurityException || e is UnauthorizedAccessException || e is IOException)
        {
            return "Windows refused to write the registration for the current user: " + e.Message;
        }
    }
}
