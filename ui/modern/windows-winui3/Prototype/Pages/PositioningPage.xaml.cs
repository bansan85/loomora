using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

// The Nail positioning page (spec 004, T081): the nail template (a PDF file, or printed on a local printer), the nail
// files and the nail plan (spec 013, PositioningPage.Plan.cs), bound to the open project through Session/PrintExport.cs
// and to the system through Services/Printing.cs.
// The augmented reality group is unavailable in this version (T088): each of its controls is shown disabled with the
// reason of the feature, and no control opens its view or the placement session window. The nail layout chosen in the
// overview (LayoutBox) is the layout the exports are made from; with none chosen, the layout of the first result is.
// The page holds no rule of the project: the nail source, the refusals and the files come from the session.
public sealed partial class PositioningPage : Page
{
    // Index of "Local printer" in the output choice, and of "Drilling G-code" in the nail files: the only file that
    // takes a feed rate.
    private const int LocalPrinterIndex = 1;
    private const int DrillingGCodeIndex = 4;
    private const int A3Index = 1;

    private const string BusyReason = "Another operation is in progress.";
    private const string NoPrinterChosen = "Choose a printer in the Printer list first.";
    private const string NoFeedRate = "The feed rate is not a number. Enter the speed in millimetres per minute, for example 1000.";
    private const string RegistrationMarksHelp =
        "Registration marks are always printed in this version: each tile has them at its corners.";
    private const string LocalPrinterHelp = "Prints the nail template on the printer chosen below.";
    private const string TemplateHelp = "Exports the nail template as a PDF file.";

    // The nail file of each radio button, in the order of the page.
    private static readonly NailFileFormat[] NailFormats =
    {
        NailFileFormat.Csv,
        NailFileFormat.Json,
        NailFileFormat.Dxf,
        NailFileFormat.Svg,
        NailFileFormat.GCode,
    };

    private static ProjectSession Session => ProjectState.Session;

    // The layout the template and the nail files are made from (null when there is none).
    private NailSource? _source;

    // The printers of the system, as the Printer list shows them (an ItemsSource list has no Items to count).
    private readonly IReadOnlyList<string> _printers = Printing.Printers();

    // An export or a print of this page is running (its session operation, when there is one, is shown by the progress
    // dialog). _applying guards ApplyState against the radio changes it makes itself.
    private bool _busy;
    private bool _applying;

    // The number fields of the page and their rules (FieldRules): a value out of range is flagged and not taken.
    private readonly FieldGate _gate = new FieldGate();

    public PositioningPage()
    {
        InitializeComponent();
        RegisterFields();
        Notice.WireAll(this);
        Unavailable.Apply(AugmentedRealityButton, "positioning.ar");
        Unavailable.Apply(ArBackButton, "positioning.ar");
        Unavailable.Apply(ArSideBox, "positioning.ar");
        Unavailable.Apply(ArMarginBox, "positioning.ar");
        Unavailable.Apply(ArToleranceBox, "positioning.ar");
        Unavailable.Apply(ExportMarkerSheetButton, "positioning.ar");
        Unavailable.Apply(StartPlacementButton, "positioning.ar");
        PrinterBox.ItemsSource = _printers;
        if (_printers.Count > 0)
            PrinterBox.SelectedIndex = 0;
        RegistrationMarksCheck.IsChecked = true;
        RegistrationMarksCheck.IsEnabled = false;
        AutomationProperties.SetHelpText(RegistrationMarksCheck, RegistrationMarksHelp);
        OutputRadios.SelectionChanged += (sender, e) =>
        {
            UpdateOutput();
            ApplyState();
        };
        NailFileRadios.SelectionChanged += (sender, e) => UpdateNailFile();
        ProjectState.Changed += (sender, e) => ApplyState();
        UpdateOutput();
        UpdateNailFile();
        ApplyState();
        ShowOnly(OverviewPanel);
    }

    private void OpenTemplate_Click(object sender, RoutedEventArgs e)
    {
        ShowOnly(TemplatePanel);
        // Without a PDF program, Print is disabled: the message says so, and Export PDF is what remains.
        if (!Printing.PdfHandlerInstalled())
            Notify(Printing.NoHandlerReason);
    }

    private void OpenNailFiles_Click(object sender, RoutedEventArgs e) => ShowOnly(NailFilesPanel);

    private void OpenPlan_Click(object sender, RoutedEventArgs e) => ShowOnly(PlanPanel);

    private void Back_Click(object sender, RoutedEventArgs e) => ShowOnly(OverviewPanel);

    // One view at a time, as in a wizard: the chosen view replaces the overview.
    private void ShowOnly(FrameworkElement shown)
    {
        OverviewPanel.Visibility = Visibility.Collapsed;
        TemplatePanel.Visibility = Visibility.Collapsed;
        NailFilesPanel.Visibility = Visibility.Collapsed;
        PlanPanel.Visibility = Visibility.Collapsed;
        // The augmented reality group is shown with the overview (disabled), and hidden while another view is shown.
        ArPanel.Visibility = shown == OverviewPanel ? Visibility.Visible : Visibility.Collapsed;
        shown.Visibility = Visibility.Visible;
    }

    // Printing needs a printer and the action says what it does; a PDF needs neither.
    private void UpdateOutput()
    {
        bool printing = OutputRadios.SelectedIndex == LocalPrinterIndex;
        PrinterBox.Visibility = printing ? Visibility.Visible : Visibility.Collapsed;
        TemplateButton.Content = printing ? "Print…" : "Export PDF…";
    }

    private void UpdateNailFile()
    {
        NailFeedBox.Visibility = NailFileRadios.SelectedIndex == DrillingGCodeIndex
            ? Visibility.Visible
            : Visibility.Collapsed;
    }

    // The states of the controls. Print is disabled with its reason when no PDF program is installed (the PDF file
    // choice and Export PDF stay) or when the system lists no printer. Export PDF, the nail files and the nail plan are
    // disabled with the reason of the session when the project cannot give a nail source (no project, unsaved changes, no
    // result on a 2D support, an operation running). The nail plan is also disabled when the layout has no nail. Each
    // disabled control gives its reason as help text.
    private void ApplyState()
    {
        if (_applying)
            return;
        _applying = true;
        try
        {
            // The layout list follows the project; the layout chosen on the page is the source when there is one.
            IReadOnlyList<LayoutInfo> layouts = FillLayouts();
            _source = LayoutBox.SelectedItem is LayoutInfo layout
                ? NailExports.ForLayout(Session, layout.Id)
                : NailExports.FirstTwoDimensional(Session);
            string? exportReason = _busy ? BusyReason : NailExports.Reason(Session, _source);

            string? printReason = !Printing.PdfHandlerInstalled()
                ? Printing.NoHandlerReason
                : _printers.Count == 0 ? Printing.NoPrinterReason : null;
            LocalPrinterRadio.IsEnabled = printReason == null;
            AutomationProperties.SetHelpText(LocalPrinterRadio, printReason ?? LocalPrinterHelp);
            if (printReason != null && OutputRadios.SelectedIndex == LocalPrinterIndex)
                OutputRadios.SelectedIndex = 0;

            bool printing = OutputRadios.SelectedIndex == LocalPrinterIndex;
            string? templateReason = printing
                ? exportReason ?? printReason ?? (PrinterBox.SelectedItem == null ? NoPrinterChosen : null)
                : exportReason;
            TemplateButton.IsEnabled = templateReason == null;
            AutomationProperties.SetHelpText(TemplateButton, templateReason ?? (printing ? LocalPrinterHelp : TemplateHelp));

            ExportNailButton.IsEnabled = exportReason == null;
            AutomationProperties.SetHelpText(ExportNailButton, exportReason ?? "Exports the nail file chosen above.");

            // The plan is drawn from the stored nails of the layout the page exports from: a layout without nails has none.
            bool hasNails = layouts.Any(candidate => candidate.Id == _source?.Layout && candidate.NailCount > 0);
            string? planReason = exportReason ?? (hasNails ? null : NoNailsHelp);
            ExportPlanButton.IsEnabled = planReason == null;
            AutomationProperties.SetHelpText(ExportPlanButton, planReason ?? PlanHelp);
        }
        finally
        {
            _applying = false;
        }
    }

    private void LayoutBox_SelectionChanged(object sender, SelectionChangedEventArgs e) => ApplyState();

    // The 2D nail layouts of the project, as the Nail layouts page lists them (LayoutStore). The layout chosen stays chosen
    // while the project still has it. Returns the list shown.
    private IReadOnlyList<LayoutInfo> FillLayouts()
    {
        uint? keep = (LayoutBox.SelectedItem as LayoutInfo)?.Id;
        IReadOnlyList<LayoutInfo> layouts = TwoDimensionalLayouts();
        LayoutBox.ItemsSource = layouts;
        LayoutBox.SelectedItem = layouts.FirstOrDefault(layout => layout.Id == keep);
        return layouts;
    }

    private static IReadOnlyList<LayoutInfo> TwoDimensionalLayouts()
    {
        if (!Session.HasProject)
            return Array.Empty<LayoutInfo>();
        var store = new LayoutStore(Session);
        return store.Layouts(store.Frames()).Where(layout => !layout.Is3D).ToList();
    }

    // Ctrl+P (ShellWindow): the same action as the Print button of the template view. It shows the template view with
    // the local printer chosen, then prints with the printer of the Printer list. When Print is disabled (no PDF
    // program, no printer, a project that gives no nail source, an operation running) the message gives its reason.
    internal async Task PrintAsync()
    {
        if (_busy)
        {
            Notify("Print is not available. " + BusyReason);
            return;
        }
        ShowOnly(TemplatePanel);
        if (!LocalPrinterRadio.IsEnabled)
        {
            Notify("Print is not available. " + AutomationProperties.GetHelpText(LocalPrinterRadio));
            return;
        }
        OutputRadios.SelectedIndex = LocalPrinterIndex;
        await PrintTemplateAsync();
    }

    // The number fields of the page and their rules (FieldRules).
    private void RegisterFields()
    {
        _gate.Add(MarginBox, MarginFrame, FieldRules.Margin.Problem);
    }

    // Export PDF, or Print, as the output choice says.
    private async void TemplateButton_Click(object sender, RoutedEventArgs e)
    {
        if (_busy)
            return;
        if (_gate.Check() is string problem)
        {
            Notice.Error("Nail template", problem + ".", "The template was not exported or printed.", "Correct the margin, then try again.");
            return;
        }
        if (OutputRadios.SelectedIndex == LocalPrinterIndex)
            await PrintTemplateAsync();
        else
            await ExportTemplateAsync();
    }

    private async Task ExportTemplateAsync()
    {
        NailSource? source = _source;
        string? reason = NailExports.Reason(Session, source);
        if (reason != null || source == null)
        {
            Notify("Export PDF is not available. " + reason);
            return;
        }
        string? path = await Pickers.PickSaveFileAsync(Handle(), UnsavedPrompt.SuggestedFileName(Session.Title) + "-template",
                                                       "PDF document", ".pdf");
        if (path == null)
            return; // a cancelled picker is not an error
        string name = "\"" + System.IO.Path.GetFileName(path) + "\"";
        _busy = true;
        ApplyState();
        try
        {
            SessionResult result = await Session.ExportTemplateAsync(path, source, TemplateSettingsOf());
            if (result.Cancelled)
                Notify("Export of the nail template to " + name + " cancelled. " + result.Unchanged);
            else if (!result.Succeeded)
                Notice.Error("Export of the nail template to " + name, result.Reason, result.Unchanged,
                             NailExports.NextStep(result.Code));
            else
                Notify("Nail template exported to " + name + ".");
        }
        finally
        {
            _busy = false;
            ApplyState();
        }
    }

    // Writes the template to a temporary file under AppData, sends it to the chosen printer, then deletes it.
    private async Task PrintTemplateAsync()
    {
        NailSource? source = _source;
        string? printer = PrinterBox.SelectedItem as string;
        string? reason = !Printing.PdfHandlerInstalled()
            ? Printing.NoHandlerReason
            : NailExports.Reason(Session, source) ?? (printer == null ? NoPrinterChosen : null);
        if (reason != null || source == null || printer == null)
        {
            Notify("Print is not available. " + reason);
            return;
        }
        string temporary = Printing.NewTemporaryPdfPath();
        _busy = true;
        ApplyState();
        try
        {
            SessionResult made = await Session.ExportTemplateAsync(temporary, source, TemplateSettingsOf());
            if (!made.Succeeded)
            {
                if (made.Cancelled)
                    Notify("Printing of the nail template cancelled. " + made.Unchanged);
                else
                    Notice.Error("Printing of the nail template", made.Reason, made.Unchanged,
                                 NailExports.NextStep(made.Code));
                return;
            }
            PrintOutcome sent = await Printing.PrintAsync(temporary, printer);
            if (sent.Succeeded)
                Notify("The nail template was sent to \"" + printer + "\".");
            else
                Notice.Error("Printing of the nail template", sent.Reason, "The template was not printed.",
                             "Export PDF and print the file from a PDF program.");
        }
        finally
        {
            _busy = false;
            ApplyState();
        }
    }

    // The nail file chosen on the page, written with the save picker.
    private async void ExportNailButton_Click(object sender, RoutedEventArgs e)
    {
        NailSource? source = _source;
        string? reason = NailExports.Reason(Session, source);
        int index = NailFileRadios.SelectedIndex;
        if (reason != null || source == null || index < 0 || index >= NailFormats.Length)
        {
            Notify("Export nail file is not available. " + reason);
            return;
        }
        NailFileFormat format = NailFormats[index];
        double feed = format == NailFileFormat.GCode ? ParseNumber(NailFeedBox.Text) : 0;
        if (double.IsNaN(feed))
        {
            Notify(NoFeedRate);
            return;
        }
        (string typeName, string extension) = FileTypeOf(format);
        string? path = await Pickers.PickSaveFileAsync(Handle(), UnsavedPrompt.SuggestedFileName(Session.Title) + "-nails",
                                                       typeName, extension);
        if (path == null)
            return;
        string name = "\"" + System.IO.Path.GetFileName(path) + "\"";
        _busy = true;
        ApplyState();
        try
        {
            SessionResult result = await Session.ExportNailFileAsync(path, source, format, feed);
            if (result.Cancelled)
                Notify("Export of the nail file to " + name + " cancelled. " + result.Unchanged);
            else if (!result.Succeeded)
                Notice.Error("Export of the nail file to " + name, result.Reason, result.Unchanged,
                             NailExports.NextStep(result.Code));
            else
                Notify("Nail file exported to " + name + ".");
        }
        finally
        {
            _busy = false;
            ApplyState();
        }
    }

    // The template settings the page chooses: the paper of the tiles, the overlap (the text as typed) and the print
    // margin (the value of the number box, passed as it is: the backend refuses a value out of range).
    private TemplateSettings TemplateSettingsOf() =>
        new TemplateSettings(TilingBox.SelectedIndex == A3Index, ParseNumber(OverlapBox.Text), MarginBox.Value);

    // A number as typed (invariant culture); NaN when it is not one, which the backend then refuses.
    private static double ParseNumber(string text) =>
        double.TryParse(text.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out double value)
            ? value
            : double.NaN;

    // The file type name and the extension of the save picker for a nail file.
    private static (string TypeName, string Extension) FileTypeOf(NailFileFormat format) => format switch
    {
        NailFileFormat.Csv => ("CSV file", ".csv"),
        NailFileFormat.Json => ("JSON file", ".json"),
        NailFileFormat.Dxf => ("DXF drawing", ".dxf"),
        NailFileFormat.Svg => ("SVG image", ".svg"),
        _ => ("G-code program", ".gcode"),
    };

    private static void Notify(string message) => ShellWindow.Current?.Notify(message);

    private static nint Handle() =>
        ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;
}
