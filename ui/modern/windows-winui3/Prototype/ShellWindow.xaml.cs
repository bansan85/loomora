// Main window of the prototype: navigation pane, notice bar and the page frame.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.ApplicationModel.DataTransfer;
using Windows.Storage.Streams;
using Windows.System;

namespace Loomora.WinUI.Prototype;

public sealed partial class ShellWindow : Window
{
    public static new ShellWindow? Current { get; private set; }

    // The default size (px). The width leaves a page of 960 px beside the open pane, so that the rail of the Supports editor stands
    // beside its stage (SupportsPage.RailBesideStageAt). The 16 px over 1200 allow for the window frame, which takes part of the width.
    internal const int DefaultWidth = 1216;
    internal const int DefaultHeight = 780;
    // The open width of the navigation pane (px). It equals OpenPaneLength of Nav in ShellWindow.xaml.
    internal const int NavPaneOpenWidth = 240;

    public ElementTheme Theme { get; private set; } = ElementTheme.Default;

    // Raised when the theme changes, so that the open secondary windows follow it.
    public static event Action<ElementTheme>? ThemeChanged;

    // The Spools icon: the same drawing as the spool of the Spools page (SpoolIcon.xaml), as an SVG loaded from memory
    // (the app is unpackaged: no Assets folder). The string is transparent, with vertical lines for the wound string.
    // The colour follows the theme: mid-grey on the light theme, white on the dark theme (the colour of the other
    // navigation icons there). Drawn on the 16 px grid: the strokes sit on whole pixels, so the lines stay sharp at the
    // size of the navigation icons.
    internal static string SpoolSvg(bool dark)
    {
        string colour = dark ? "#FFFFFF" : "#555555";
        return "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'>" +
            $"<rect x='0' y='1' width='2' height='14' fill='{colour}'/>" +
            $"<rect x='14' y='1' width='2' height='14' fill='{colour}'/>" +
            $"<rect x='2.5' y='4.5' width='11' height='7' fill='none' stroke='{colour}' stroke-width='1'/>" +
            $"<path d='M5.5 4.5V11.5M8.5 4.5V11.5M11.5 4.5V11.5' stroke='{colour}' stroke-width='1'/>" +
            "</svg>";
    }

    public ShellWindow()
    {
        InitializeComponent();
        // Applies the wheel turns that the touchpad driver posts to this window.
        PostedWheelRouter.Attach(this);
        Current = this;
        // The stored theme is set before the window is shown (the window is activated after its construction).
        ApplyTheme(ThemeOf(Settings.Current.Theme));
        SetUnavailableText();
        // The Spools icon follows the theme in use: drawn when the window is laid out, and again at each theme change.
        RootGrid.Loaded += (sender, args) => _ = LoadSpoolIconAsync();
        RootGrid.ActualThemeChanged += (sender, args) => _ = LoadSpoolIconAsync();
        AppWindow.Resize(new Windows.Graphics.SizeInt32(DefaultWidth, DefaultHeight));
        // The title bar holds the project commands: the window drags by its empty parts, and the caption buttons keep their room.
        ExtendsContentIntoTitleBar = true;
        SetTitleBar(ShellBar.DragBar);
        AppWindow.TitleBar.PreferredHeightOption = TitleBarHeightOption.Tall;
        ShellBar.Attach(AppWindow);
        // Shortcut hints are not shown as automatic tooltips: the buttons show them in their own tooltip.
        RootGrid.KeyboardAcceleratorPlacementMode = KeyboardAcceleratorPlacementMode.Hidden;
        // New, Open, Save and Save as are the commands of Session/ProjectCommands.cs, the same as the buttons of the title bar.
        AddAccelerator(VirtualKey.N, () => _ = ProjectCommands.NewAsync());
        AddAccelerator(VirtualKey.O, () => _ = ProjectCommands.OpenAsync());
        AddAccelerator(VirtualKey.S, () => _ = ProjectCommands.SaveAsync());
        AddAccelerator(VirtualKey.S, () => _ = ProjectCommands.SaveAsAsync(), VirtualKeyModifiers.Control | VirtualKeyModifiers.Shift);
        // Print is the action of the Nail positioning page (the nail template on a local printer): Ctrl+P runs it
        // from any page, which then shows that page's template view.
        AddAccelerator(VirtualKey.P, () => _ = PrintAsync());
        // The status texts and info bars that are live regions raise the event a screen reader listens to.
        LiveRegions.Watch(NoticeBar);
        // A closed bar is collapsed: it has no automation peer then, and a screen reader does not find an empty bar.
        NoticeBar.Closed += (sender, args) => NoticeBar.Visibility = Visibility.Collapsed;
        ContentFrame.Navigated += (sender, args) => LiveRegions.WatchWhenLoaded(args.Content);
        Nav.SelectedItem = ProjectItem;
        ProjectState.Changed += ProjectState_Changed;
        ProjectState.Session.ReportChanged += Session_ReportChanged;
        // The project state is static: a project that finishes opening after the window closed must not set its title.
        Closed += (sender, args) =>
        {
            ProjectState.Changed -= ProjectState_Changed;
            ProjectState.Session.ReportChanged -= Session_ReportChanged;
        };
        AppWindow.Closing += AppWindow_Closing;
        // Install filters the input thread windows of Windows App SDK: the ones that exist once the window is shown, and the
        // popup windows made later (its first call sets the hook for them). It runs at each activation.
        Activated += (sender, args) => InputThreadMouseMoveFilter.Install();
        UpdateTitle();
    }

    // The reason of an unavailable section (Session/Unavailable.cs) is the help text of its item, and part of its
    // accessible name, so that a screen reader says why the item cannot be chosen. The items are disabled in the XAML.
    private void SetUnavailableText()
    {
        SetUnavailableText(NetworkItem, "Network");
        SetUnavailableText(TransferItem, "Transfer");
    }

    private static void SetUnavailableText(NavigationViewItem item, string label)
    {
        string? reason = Navigation.UnavailableReasonOf(item.Tag as string);
        if (reason == null)
            return;
        AutomationProperties.SetName(item, label + ", not available: " + reason);
        AutomationProperties.SetHelpText(item, reason);
    }

    // Loads the SVG of the Spools icon for the theme in use, from a memory stream. A load that ends after the theme changed
    // is dropped: the load that the change started sets the icon.
    private async System.Threading.Tasks.Task LoadSpoolIconAsync()
    {
        bool dark = IsDarkTheme();
        using InMemoryRandomAccessStream stream = new InMemoryRandomAccessStream();
        using (DataWriter writer = new DataWriter(stream.GetOutputStreamAt(0)))
        {
            writer.WriteString(SpoolSvg(dark));
            await writer.StoreAsync();
            await writer.FlushAsync();
            writer.DetachStream();
        }
        stream.Seek(0);
        SvgImageSource source = new SvgImageSource();
        await source.SetSourceAsync(stream);
        if (dark == IsDarkTheme())
            SpoolsIcon.Source = source;
    }

    // The theme in use: ElementTheme.Default follows Windows, so the actual theme is the one that counts.
    private bool IsDarkTheme() => RootGrid.ActualTheme == ElementTheme.Dark;

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        UpdateTitle();
    }

    // A report that is worth a look (Session/ReportText.cs) opens its popup when the Open that made it is over. The popup is
    // shown again by the warning icon of the title bar.
    private async void Session_ReportChanged(object? sender, EventArgs e)
    {
        await ProjectState.Session.WaitIdleAsync();
        await ShowReportAsync();
    }

    // Shows the popup of the last report, when there is one and it is worth showing. Does nothing otherwise.
    internal async Task ShowReportAsync()
    {
        SessionReport? report = ProjectState.Session.LastReport;
        if (report == null || RootGrid.XamlRoot == null)
            return;
        ReportContent content = ReportText.Build(report);
        if (content.IsWorthShowing(ProjectState.Session.IsLight))
            await ReportDialog.ShowAsync(RootGrid.XamlRoot, report, content);
    }

    // Closing the window is the quit of the application. With unsaved changes it asks first (Save, Discard,
    // Cancel; Cancel keeps the window open, and so does a save that fails). While an operation is running
    // (a save in progress) the close waits for it to end before asking: a save is never abandoned half way.
    // A computation running is asked about only after the unsaved-changes question is continued (FR-015):
    // confirmed, it is stopped and nothing from it is saved; refused, the window stays open and the run goes on.
    private bool _closeConfirmed;
    private bool _closeAsking;

    private async void AppWindow_Closing(AppWindow sender, AppWindowClosingEventArgs args)
    {
        if (_closeConfirmed)
            return;
        args.Cancel = true;
        if (_closeAsking)
            return;
        _closeAsking = true;
        bool proceed;
        try
        {
            // The values of the editor are stored first (a refused value keeps the window open), then the unsaved changes are asked about.
            proceed = await CommitOpenEditorAsync() && await ProjectState.ConfirmDiscardAsync(RootGrid.XamlRoot);
            if (proceed && PathComputationSession.Shared.IsRunning)
                proceed = await RunPrompt.ConfirmStopAsync(RootGrid.XamlRoot,
                                                           "A computation is running. Closing the window stops it.",
                                                           "Stop and close");
            // The run, if any, is stopped and its worker awaited before the session closes.
            if (proceed)
                await PathComputationSession.Shared.CloseAsync();
        }
        finally
        {
            _closeAsking = false;
        }
        if (proceed)
        {
            ProjectState.Session.Close();
            _closeConfirmed = true;
            Close();
        }
    }

    // Window title: the title of the project, then the application name.
    private void UpdateTitle()
    {
        Title = ProjectState.Title + " — Loomora";
    }

    // The path viewer over the window (a click on the drawing of the Compute path).
    internal PathViewer Viewer => PathViewerPanel;

    public void Notify(string message)
    {
        NoticeBar.Visibility = Visibility.Visible;
        NoticeBar.Message = message;
        NoticeBar.IsOpen = true;
    }

    // Selects a section of the navigation (by its tag) and shows its page.
    public void ShowSection(string tag)
    {
        NavigationViewItem? item = FindTab(tag);
        if (item != null)
            Nav.SelectedItem = item;
    }

    private NavigationViewItem? FindTab(string tag) => FindItem(Nav.MenuItems, tag) ?? FindItem(Nav.FooterMenuItems, tag);

    // Gives the focus to the project title of the title bar, with its whole text selected (ShellTitleBar.FocusTitle).
    public void FocusProjectTitle() => ShellBar.FocusTitle();

    private static NavigationViewItem? FindItem(IEnumerable<object> items, string tag)
    {
        foreach (object entry in items)
        {
            if (entry is NavigationViewItem item && item.Tag as string == tag)
                return item;
        }
        return null;
    }

    // Applies a theme to this window and to every open secondary window (ThemeChanged).
    public void ApplyTheme(ElementTheme theme)
    {
        Theme = theme;
        RootGrid.RequestedTheme = theme;
        ThemeChanged?.Invoke(theme);
    }

    // The WinUI theme of a theme token of settings.json: "light" and "dark" are fixed, "system" follows Windows.
    public static ElementTheme ThemeOf(string token) => token switch
    {
        "light" => ElementTheme.Light,
        "dark" => ElementTheme.Dark,
        _ => ElementTheme.Default,
    };

    // Writes the settings at once. A failure is an error notice: the file keeps its last values, and the new value
    // stays in use until the application closes.
    public static void SaveSettings()
    {
        try
        {
            Settings.Current.Save();
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            Notice.Error("Save of the settings", "The settings file cannot be written.",
                         "The settings file is unchanged, and the new value applies until the application closes.",
                         "Check that the application data folder can be written, then change the setting again.");
        }
    }

    private void AddAccelerator(VirtualKey key, Action action, VirtualKeyModifiers modifiers = VirtualKeyModifiers.Control)
    {
        KeyboardAccelerator accelerator = new KeyboardAccelerator
        {
            Key = key,
            Modifiers = modifiers,
        };
        accelerator.Invoked += (sender, args) =>
        {
            action();
            args.Handled = true;
        };
        RootGrid.KeyboardAccelerators.Add(accelerator);
    }

    // Ctrl+P: opens the Nail positioning page when another page is shown, then runs its Print action.
    private async Task PrintAsync()
    {
        if (ContentFrame.Content is not PositioningPage)
        {
            ShowSection("positioning");
            if (ContentFrame.Content is not PositioningPage)
            {
                Notify("Print is not available. Open the Nail positioning page to print the nail template.");
                return;
            }
        }
        await ((PositioningPage)ContentFrame.Content).PrintAsync();
    }

    // The paths of the files a drag carries; empty when it carries no file.
    private static async Task<IReadOnlyList<string>> DroppedPathsAsync(DataPackageView view)
    {
        if (!view.Contains(StandardDataFormats.StorageItems))
            return new List<string>();
        IReadOnlyList<Windows.Storage.IStorageItem> items = await view.GetStorageItemsAsync();
        return items.Select(item => item.Path).ToList();
    }

    // A drop is accepted when it is exactly one .loomora file: it then opens as a project.
    private async void Root_DragOver(object sender, DragEventArgs e)
    {
        if (!e.DataView.Contains(StandardDataFormats.StorageItems))
            return;
        DragOperationDeferral deferral = e.GetDeferral();
        try
        {
            IReadOnlyList<string> paths = await DroppedPathsAsync(e.DataView);
            if (Activation.SingleProjectFile(paths) != null)
            {
                e.AcceptedOperation = DataPackageOperation.Copy;
                e.DragUIOverride.Caption = "Open project";
            }
            else
            {
                e.AcceptedOperation = DataPackageOperation.None;
                e.DragUIOverride.Caption = "Drop one .loomora project file";
            }
        }
        finally
        {
            deferral.Complete();
        }
    }

    private async void Root_Drop(object sender, DragEventArgs e)
    {
        if (!e.DataView.Contains(StandardDataFormats.StorageItems))
            return;
        e.Handled = true;
        IReadOnlyList<string> paths;
        DragOperationDeferral deferral = e.GetDeferral();
        try
        {
            paths = await DroppedPathsAsync(e.DataView);
        }
        finally
        {
            deferral.Complete();
        }
        await OpenDroppedAsync(paths);
    }

    // What a drop does with the paths it carries; the ui-test `drop` step calls it too when the window
    // is not reachable as an OLE drop target (UiTest/FileDrop.cs). One .loomora file opens through the
    // same entry point as the command line; any other drop is a message and changes nothing.
    internal async Task OpenDroppedAsync(IReadOnlyList<string> paths)
    {
        string? path = Activation.SingleProjectFile(paths);
        if (path == null)
            Notify("Only one .loomora project file can be opened by dropping it on the window.");
        else
            await Activation.OpenPathAsync(path);
    }

    // The section whose page is shown, and the flag that tells the selection set back by RestoreSelection apart.
    private string? _shownTag;
    // The title of the section whose page is shown (the header of the shell, RefreshHeader).
    private string? _shownTitle;
    private bool _restoringSelection;

    // True while the editor of the shown page is being saved before the shell leaves its tab (LeaveEditorAsync).
    private bool _leavingEditor;

    private void Nav_SelectionChanged(NavigationView sender, NavigationViewSelectionChangedEventArgs args)
    {
        if (_restoringSelection)
            return;
        if (args.SelectedItemContainer?.Tag is string tag)
        {
            // Guard: a section that is not available is never navigated to, even when it is selected by code.
            string? reason = Navigation.UnavailableReasonOf(tag);
            if (reason != null)
            {
                Notify(reason);
                RestoreSelection();
                return;
            }
            if (_leavingEditor)
            {
                RestoreSelection();
                return;
            }
            if (ContentFrame.Content is IEditorTab { EditorOpen: true } editor)
            {
                // The selection stays on the shown tab until the editor is saved: the tab changes only when it can be left.
                RestoreSelection();
                _ = LeaveAndShowAsync(editor, tag);
                return;
            }
            ShowPage(tag);
        }
    }

    // A click on the tab already shown raises no SelectionChanged: the editor of the page is left (saved or added), and the
    // page then shows its list. A click on another tab is a selection change (Nav_SelectionChanged).
    private async void Nav_ItemInvoked(NavigationView sender, NavigationViewItemInvokedEventArgs args)
    {
        if ((args.InvokedItemContainer?.Tag as string) != _shownTag || _leavingEditor)
            return;
        if (ContentFrame.Content is IEditorTab editor && await LeaveEditorAsync(editor))
            editor.ShowList();
    }

    // Leaves the editor of the shown page for the section `tag`. The page of `tag` is shown only when the editor was left.
    // Stores the values the open editor holds and has not stored yet, before a save-like command or the window close. True when the
    // command may go on; a refused value stops it, and the editor shows the reason.
    internal async Task<bool> CommitOpenEditorAsync()
    {
        if (ContentFrame.Content is not IEditorTab editor)
            return true;
        return EditorLeave.CommitsStored(new[] { await editor.CommitPendingAsync() });
    }

    private async Task LeaveAndShowAsync(IEditorTab editor, string tag)
    {
        if (!await LeaveEditorAsync(editor))
            return;
        SelectQuietly(FindTab(tag));
        ShowPage(tag);
    }

    // Saves the editor of the shown page. False when the editor cannot be left: the page shows the reason.
    private async Task<bool> LeaveEditorAsync(IEditorTab editor)
    {
        _leavingEditor = true;
        try
        {
            return await editor.TryLeaveEditorAsync();
        }
        finally
        {
            _leavingEditor = false;
        }
    }

    // Shows the page of a section, and records it as the shown page.
    private void ShowPage(string tag)
    {
        System.Type? page = Navigation.PageTypeOf(tag);
        if (page != null)
        {
            // No entrance animation: the page is shown at once (a Frame animation adds about 0.4 s to every switch).
            ContentFrame.Navigate(page, null, new SuppressNavigationTransitionInfo());
            _shownTag = tag;
        }
        _shownTitle = Navigation.Find(tag)?.Title;
        RefreshHeader();
    }

    // Shows the header of the shown page: its title, and the sub-window the page is in (ISubWindowTab). The pages call it when
    // their sub-window opens or closes.
    public void RefreshHeader()
    {
        if (_shownTitle == null)
        {
            Nav.Header = null;
            return;
        }
        ISubWindowTab? tab = ContentFrame.Content as ISubWindowTab;
        Nav.Header = new PageHeader(_shownTitle, tab?.SubWindowName, tab);
    }

    // Puts the selection back on the section whose page is shown (Home before any page is shown).
    private void RestoreSelection()
    {
        NavigationViewItem? shown = null;
        if (_shownTag != null)
            shown = FindTab(_shownTag);
        SelectQuietly(shown ?? ProjectItem);
    }

    // Selects an item of the navigation without the selection handler: the caller shows the page of the item.
    private void SelectQuietly(NavigationViewItem? item)
    {
        _restoringSelection = true;
        try
        {
            Nav.SelectedItem = item;
        }
        finally
        {
            _restoringSelection = false;
        }
    }
}
