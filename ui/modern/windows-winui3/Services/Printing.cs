// The direct printing of the UI (research D7, fallback print-direct of research D16). The backend makes the PDF
// bytes; this service only hands a PDF file to the system. It checks that a PDF program is installed (the shell's
// "open" command for .pdf, the person's choice first), lists the printers installed on this system, and sends a
// PDF file to a printer with the printto verb. The file is a temporary copy under the application data folder
// (AppData\print) and is deleted once the print program has finished with it.
//
// Where no PDF program is installed only Print is disabled, with NoHandlerReason; Export PDF stays (the fallback
// `print-direct` of docs/implementation/validation/fallbacks.json).
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Services;

// The outcome of a print job: Reason is a sentence for the person when the job was not handed over.
internal sealed record PrintOutcome(bool Succeeded, string Reason);

internal static partial class Printing
{
    // Why Print is disabled when no PDF program is installed (the text of the disabled control and of the message).
    public const string NoHandlerReason =
        "No PDF program is installed on this device, so the template cannot be printed directly. " +
        "Export PDF and print the file from a PDF program.";

    // Why Print is disabled when the system lists no printer.
    public const string NoPrinterReason =
        "No printer is installed on this device. Export PDF and print the file from a device that has one.";

    private const uint AssocStrCommand = 1;        // ASSOCSTR_COMMAND
    private const uint PrinterEnumLocal = 2;       // PRINTER_ENUM_LOCAL
    private const uint PrinterEnumConnections = 4; // PRINTER_ENUM_CONNECTIONS
    private const uint PrinterInfoLevel4 = 4;      // PRINTER_INFO_4: name, server, attributes
    private const int PrintWaitMilliseconds = 120000;

    // True when the shell has a program that opens PDF files. Checked at each use: the answer can change while the
    // application runs, and the check is cheap.
    public static bool PdfHandlerInstalled()
    {
#if LOOMORA_UI_TEST_DOUBLE
        if (Environment.GetEnvironmentVariable("LOOMORA_TEST_NO_PDF_HANDLER") == "1")
            return false;
#endif
        uint length = 0;
        // With no output buffer the shell answers S_FALSE and the length it needs; with no association it fails.
        int hr = AssocQueryStringW(0, AssocStrCommand, ".pdf", "open", IntPtr.Zero, ref length);
        return (hr == 0 || hr == 1) && length > 0;
    }

    // The printers installed on this system (local printers and network connections), in the order the system
    // lists them. Empty when the list cannot be read.
    public static IReadOnlyList<string> Printers()
    {
        var names = new List<string>();
        EnumPrinters(PrinterEnumLocal | PrinterEnumConnections, IntPtr.Zero, PrinterInfoLevel4, IntPtr.Zero, 0,
                     out uint needed, out _);
        if (needed == 0)
            return names;
        IntPtr buffer = Marshal.AllocHGlobal((int)needed);
        try
        {
            if (!EnumPrinters(PrinterEnumLocal | PrinterEnumConnections, IntPtr.Zero, PrinterInfoLevel4, buffer,
                              needed, out needed, out uint returned))
                return names;
            int size = Marshal.SizeOf<PrinterInfo4>();
            for (int i = 0; i < returned; i++)
            {
                PrinterInfo4 info = Marshal.PtrToStructure<PrinterInfo4>(IntPtr.Add(buffer, i * size));
                string? name = Marshal.PtrToStringUni(info.Name);
                if (!string.IsNullOrEmpty(name))
                    names.Add(name);
            }
        }
        finally
        {
            Marshal.FreeHGlobal(buffer);
        }
        return names;
    }

    // A new temporary file name for a PDF to print, under the application data folder.
    public static string NewTemporaryPdfPath()
    {
        string folder = Path.Combine(AppData.Root, "print");
        Directory.CreateDirectory(folder);
        return Path.Combine(folder, "template-" + Guid.NewGuid().ToString("N") + ".pdf");
    }

    // Sends a PDF file to a printer with the printto verb of the shell. The job is handed over when the print
    // program starts; the call returns when that program has exited (or after two minutes), then the temporary file
    // is deleted, whatever the outcome. Runs on a worker thread.
    public static Task<PrintOutcome> PrintAsync(string pdfPath, string printer) =>
        Task.Run(() => PrintNow(pdfPath, printer));

    private static PrintOutcome PrintNow(string pdfPath, string printer)
    {
        try
        {
            if (!PdfHandlerInstalled())
                return new PrintOutcome(false, NoHandlerReason);
            var info = new ProcessStartInfo(pdfPath)
            {
                UseShellExecute = true,
                Verb = "printto",
                Arguments = "\"" + printer.Replace("\"", string.Empty) + "\"",
            };
            using Process? process = Process.Start(info);
            process?.WaitForExit(PrintWaitMilliseconds);
            return new PrintOutcome(true, string.Empty);
        }
        catch (Win32Exception e)
        {
            return new PrintOutcome(false, "The PDF program could not print the file (" + e.Message + ").");
        }
        catch (InvalidOperationException e)
        {
            return new PrintOutcome(false, "The PDF program could not print the file (" + e.Message + ").");
        }
        finally
        {
            DeleteQuietly(pdfPath);
        }
    }

    private static void DeleteQuietly(string path)
    {
        try
        {
            File.Delete(path);
        }
        catch (IOException)
        {
            // The temporary copy stays until the next start; it is never read again.
        }
        catch (UnauthorizedAccessException)
        {
            // Same as above.
        }
    }

    // PRINTER_INFO_4 of winspool.h.
    [StructLayout(LayoutKind.Sequential)]
    private struct PrinterInfo4
    {
        public IntPtr Name;
        public IntPtr Server;
        public uint Attributes;
    }

    // shlwapi!AssocQueryStringW: the command of a file type for a verb, as the shell resolves it for this user.
    [LibraryImport("shlwapi.dll", EntryPoint = "AssocQueryStringW", StringMarshalling = StringMarshalling.Utf16)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static partial int AssocQueryStringW(uint flags, uint str,
                                                 [MarshalAs(UnmanagedType.LPWStr)] string association,
                                                 [MarshalAs(UnmanagedType.LPWStr)] string? extra,
                                                 IntPtr output, ref uint length);

    // winspool!EnumPrintersW (the name is NULL: the printers of this system).
    [LibraryImport("winspool.drv", EntryPoint = "EnumPrintersW", StringMarshalling = StringMarshalling.Utf16,
                   SetLastError = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool EnumPrinters(uint flags, IntPtr name, uint level, IntPtr buffer, uint size,
                                             out uint needed, out uint returned);
}
