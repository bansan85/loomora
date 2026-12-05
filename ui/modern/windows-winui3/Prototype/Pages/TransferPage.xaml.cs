using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class TransferPage : Page
{
    private const string ExportHelp = "Writes a copy of the saved project to a file of your choice, with the options above.";
    private const string FullDisabledHelp = "A light project has no sources or processing data, so it can only be " +
                                            "exported with the light profile.";

    // Export options (moved from the Project page): the profile the person chose (a light project always exports as light),
    // whether only the checked results are exported, and the rows of the result list with the results the person checked.
    private ExportProfile _profile = ExportProfile.Full;
    private bool _selectedOnly;
    private bool _exportSync;
    private readonly HashSet<uint> _checkedResults = new HashSet<uint>();
    private List<uint> _rowIds = new List<uint>();
    private string? _rowsKey;
    private string? _rowsProject;

    // The results of the project in the export list: the latest load is the one shown (see RefreshResults).
    private int _resultsGeneration;
    private string? _resultsKey;
    private bool _resultsDeferred;

    private static ProjectSession Session => ProjectState.Session;

    public TransferPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
        // The Transfer section is not available in this version (Session/Unavailable.cs): its buttons are shown
        // disabled with the reason, and the page cannot be reached from the navigation either.
        Unavailable.Apply(ScanButton, "transfer");
        Unavailable.Apply(SendButton, "transfer");
        // No device is discovered in this version: the lists stay empty. The results are the project's own.
        ConnectedList.ItemsSource = Array.Empty<string>();
        BluetoothList.ItemsSource = Array.Empty<string>();
        ResultList.ItemsSource = ResultItems.Read(ProjectState.Session);
        ProfileRadios.SelectionChanged += (sender, e) => Refresh();
        ResultList.SelectionChanged += (sender, e) => Refresh();
        Refresh();
        // The page is cached by its frame: it listens to the events only while it is shown.
        Loaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Changed += ProjectState_Changed;
            ResultRowSource.MenuClosed -= ResultMenu_Closed;
            ResultRowSource.MenuClosed += ResultMenu_Closed;
            RefreshExport();
        };
        Unloaded += (sender, e) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ResultRowSource.MenuClosed -= ResultMenu_Closed;
        };
        RefreshExport();
    }

    // The results selected in the list, in the list order.
    private List<ResultRecord> ChosenResults() => ResultList.SelectedItems.OfType<ResultRecord>().ToList();

    // Index 0 is the Light profile, index 1 the Full profile.
    private bool IsLightProfile => ProfileRadios.SelectedIndex != 1;

    // The QR code and the pairing text describe the chosen results and profile; the send button needs a result.
    private void Refresh()
    {
        List<ResultRecord> chosen = ChosenResults();
        string profile = IsLightProfile ? "Light profile" : "Full profile";

        if (chosen.Count == 0)
        {
            QrText.Text = "QR code placeholder\nNo result chosen";
            ResultsText.Text = "Choose at least one result to send.";
        }
        else
        {
            string names = string.Join(", ", chosen.Select(result => result.Name));
            QrText.Text = "QR code placeholder\n" + Count(chosen.Count, "result") + ", " + profile;
            ResultsText.Text = "Sends " + Count(chosen.Count, "result") + " (" + names + ") with the " + profile + ".";
        }
    }

    private static string Count(int number, string noun)
    {
        return number + " " + noun + (number == 1 ? "" : "s");
    }

    private static Visibility VisibilityOf(bool shown) => shown ? Visibility.Visible : Visibility.Collapsed;

    private void ProjectState_Changed(object? sender, EventArgs e) => RefreshExport();

    // ---- the results and the export options (moved from the Project page) ----

    // The export options follow the open project: a light project cannot be exported as full (the radio is disabled with the
    // reason), the result list is the one of the project, and Export is disabled with the reason while the project has no saved
    // file, has unsaved changes or the session is busy.
    private void RefreshExport()
    {
        bool light = Session.IsReadOnly;
        ExportFullRadio.IsEnabled = !light;
        AutomationProperties.SetHelpText(ExportFullRadio, light ? FullDisabledHelp : string.Empty);
        int wanted = light || _profile == ExportProfile.Light ? 1 : 0;
        if (ExportProfileGroup.SelectedIndex != wanted)
        {
            _exportSync = true;
            try
            {
                ExportProfileGroup.SelectedIndex = wanted;
            }
            finally
            {
                _exportSync = false;
            }
        }

        RefreshResultRows();

        string? reason = ProjectCommands.ExportDisabledReason();
        ExportButton.IsEnabled = reason == null;
        AutomationProperties.SetHelpText(ExportButton, reason ?? ExportHelp);
        ExportHint.Text = reason ?? string.Empty;

        RefreshResults();
    }

    // The results of the project in a list: thumbnail, name and facts, and the menu that renames or deletes each one
    // (the rows are read-only for a light project and for a result on a 3D frame). Only the latest call is shown.
    // The list is replaced only when what the rows show has changed (the key of ResultRowSource.KeyOf), never while
    // the menu of one of its rows is open, and a load of rows that are already being loaded is not started again.
    private async void RefreshResults()
    {
        if (ResultRowSource.IsMenuOpen)
        {
            _resultsDeferred = true;
            return;
        }
        _resultsDeferred = false;
        IReadOnlyList<ResultRecord> records = ResultItems.Read(Session);
        string key = ResultRowSource.KeyOf(Session, records);
        if (key == _resultsKey)
            return;
        _resultsKey = key;
        int generation = ++_resultsGeneration;
        List<ResultRow> rows = await ResultRowSource.LoadAsync(Session, "transfer", forWorkshop: false, records);
        if (generation != _resultsGeneration)
            return;
        if (ResultRowSource.IsMenuOpen)
        {
            // A menu opened while the rows were loading: the list stays as it is and is rebuilt once the menu closed.
            _resultsKey = null;
            _resultsDeferred = true;
            return;
        }
        ExportResultsList.ItemsSource = rows;
    }

    private void ResultMenu_Closed(object? sender, EventArgs e)
    {
        if (_resultsDeferred)
            RefreshResults();
    }

    private void ResultActions_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: ResultRow row } element)
            ResultRowSource.ShowMenu(element, row);
    }

    // One check box per result of the open project, with the id the matrix names it by in its automation id
    // (transfer.result<N>-check) and the number of lines read through the reader. Rebuilt only when the project
    // or its results change, so a check is kept while the person edits the title.
    private void RefreshResultRows()
    {
        IReadOnlyList<uint> ids = Session.HasProject ? Session.Items(Native.KindResult) : Array.Empty<uint>();
        string project = Session.HasProject ? Session.ProjectId ?? Session.Path ?? string.Empty : string.Empty;
        string key = project + "|" + string.Join(",", ids);
        if (key != _rowsKey)
        {
            _rowsKey = key;
            if (project != _rowsProject)
            {
                _rowsProject = project;
                _checkedResults.Clear();
            }
            _checkedResults.IntersectWith(ids);
            _rowIds = ids.ToList();
            HashSet<uint> on3D = ResultChoices.Of(Session).Where(choice => choice.Is3D).Select(choice => choice.Id).ToHashSet();
            _checkedResults.ExceptWith(on3D);
            ExportResultRows.Children.Clear();
            foreach (uint id in _rowIds)
                ExportResultRows.Children.Add(MakeResultRow(id, on3D.Contains(id)));
        }
        ExportResultRows.Visibility = _selectedOnly && _rowIds.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
        ExportNoResultsText.Visibility = _selectedOnly && _rowIds.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // A result on a 3D frame is listed disabled and unchecked, "3D, planned" (FR-013): it is not offered to a subset
    // export. It still goes with All results, unchanged.
    private CheckBox MakeResultRow(uint id, bool is3D)
    {
        string label = "Result " + id;
        long lines = Session.ReaderHandle == 0 ? -1 : Native.ResultStepCount(Session.ReaderHandle, id);
        string content = lines < 0 ? label : label + ": " + Count((int)Math.Min(lines, int.MaxValue), "line");
        var box = new CheckBox { Content = content, IsChecked = _checkedResults.Contains(id) };
        AutomationProperties.SetName(box, "Include " + label);
        if (is3D)
        {
            box.IsEnabled = false;
            box.IsChecked = false;
            AutomationProperties.SetHelpText(box, "3D, planned. " + (Unavailable.Find("support.3d")?.Reason ?? string.Empty));
        }
        AutomationProperties.SetAutomationId(box, "transfer.result" + id + "-check");
        box.Checked += (sender, e) => _checkedResults.Add(id);
        box.Unchecked += (sender, e) => _checkedResults.Remove(id);
        return box;
    }

    private void FullProfile_Checked(object sender, RoutedEventArgs e)
    {
        if (!_exportSync)
            _profile = ExportProfile.Full;
    }

    private void LightProfile_Checked(object sender, RoutedEventArgs e)
    {
        if (!_exportSync)
            _profile = ExportProfile.Light;
    }

    private void AllResults_Checked(object sender, RoutedEventArgs e)
    {
        _selectedOnly = false;
        RefreshResultRows();
    }

    private void SelectedResults_Checked(object sender, RoutedEventArgs e)
    {
        _selectedOnly = true;
        RefreshResultRows();
    }

    // Export: the destination picker, then the session export with the profile and the results of the options.
    // Selected results with no result checked goes to the session as an empty list, which it refuses (the message
    // is shown in the notice bar like any other refusal). The warnings of a successful export are listed in the
    // export report below the options.
    private async void Export_Click(object sender, RoutedEventArgs e)
    {
        ExportProfile profile = Session.IsReadOnly ? ExportProfile.Light : _profile;
        IReadOnlyList<uint>? ids = _selectedOnly ? _rowIds.Where(_checkedResults.Contains).ToList() : null;
        ProjectCommands.ExportRun? run = await ProjectCommands.ExportAsync(profile, ids);
        if (run != null && run.Result.Succeeded)
            ShowExportReport(run);
    }

    // The report after a successful export: where it went and with what, and the backend warnings.
    private void ShowExportReport(ProjectCommands.ExportRun run)
    {
        List<string> warnings = run.Result.Issues.Where(issue => !issue.IsError).Select(ProjectPage.IssueText).ToList();
        ExportReportText.Text = "Export to \"" + Path.GetFileName(run.Path) + "\" with the " +
                                (run.Profile == ExportProfile.Light ? "light" : "full") + " profile and " +
                                Count(run.ResultCount, "result") + ": no error, " + Count(warnings.Count, "warning") + ".";
        ExportReportText.Visibility = Visibility.Visible;
        Visibility warningsVisibility = VisibilityOf(warnings.Count > 0);
        ExportWarningsHeading.Visibility = warningsVisibility;
        ExportWarningsList.ItemsSource = warnings;
        ExportWarningsList.Visibility = warningsVisibility;
    }
}
