// Main window of the prototype: navigation pane, notice bar and the page frame.
using System;
using System.Collections.Generic;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Storage.Streams;
using Windows.System;

namespace Loomora.WinUI.Prototype;

public sealed partial class ShellWindow : Window
{
    public static new ShellWindow? Current { get; private set; }

    public ElementTheme Theme { get; private set; } = ElementTheme.Default;

    // Raised when the theme changes, so that the open secondary windows follow it.
    public static event Action<ElementTheme>? ThemeChanged;

    // The Spools icon: the same drawing as the spool of the Spools page (SpoolIcon.xaml), as an SVG loaded from memory
    // (the app is unpackaged: no Assets folder). The thread is transparent, with vertical lines for the wound string.
    // Mid-grey instead of the theme colour, so it reads on both themes.
    private const string SpoolSvg =
        "<svg xmlns='http://www.w3.org/2000/svg' width='40' height='32' viewBox='4 8 40 32'>" +
        "<rect x='10' y='14' width='28' height='20' rx='2' fill='none' stroke='#8A8A8A' stroke-width='1.6'/>" +
        "<path d='M16 14V34M22 14V34M28 14V34M34 14V34' stroke='#8A8A8A' stroke-width='1.6' stroke-opacity='0.5'/>" +
        "<rect x='4' y='8' width='6' height='32' rx='2' fill='#8A8A8A'/>" +
        "<rect x='38' y='8' width='6' height='32' rx='2' fill='#8A8A8A'/>" +
        "</svg>";

    public ShellWindow()
    {
        InitializeComponent();
        Current = this;
        _ = LoadSpoolIconAsync();
        AppWindow.Resize(new Windows.Graphics.SizeInt32(1180, 780));
        AddAccelerator(VirtualKey.N, "New project");
        AddAccelerator(VirtualKey.O, "Open project");
        AddAccelerator(VirtualKey.S, "Save project");
        AddAccelerator(VirtualKey.P, "Print");
        Nav.SelectedItem = ProjectItem;
        ProjectState.Changed += ProjectState_Changed;
        AppWindow.Closing += AppWindow_Closing;
        UpdateTitle();
    }

    // Loads the SVG of the Spools icon from a memory stream.
    private async System.Threading.Tasks.Task LoadSpoolIconAsync()
    {
        using InMemoryRandomAccessStream stream = new InMemoryRandomAccessStream();
        using (DataWriter writer = new DataWriter(stream.GetOutputStreamAt(0)))
        {
            writer.WriteString(SpoolSvg);
            await writer.StoreAsync();
            await writer.FlushAsync();
            writer.DetachStream();
        }
        stream.Seek(0);
        SvgImageSource source = new SvgImageSource();
        await source.SetSourceAsync(stream);
        SpoolsIcon.Source = source;
    }

    private void ProjectState_Changed(object? sender, EventArgs e)
    {
        UpdateTitle();
    }

    // Closing with unsaved changes asks first; Cancel keeps the window open.
    private bool _closeConfirmed;
    private bool _closeAsking;

    private async void AppWindow_Closing(AppWindow sender, AppWindowClosingEventArgs args)
    {
        if (_closeConfirmed || !ProjectState.IsDirty)
            return;
        args.Cancel = true;
        if (_closeAsking)
            return;
        _closeAsking = true;
        bool proceed = await ProjectState.ConfirmDiscardAsync(RootGrid.XamlRoot);
        _closeAsking = false;
        if (proceed)
        {
            _closeConfirmed = true;
            Close();
        }
    }

    // Window title: "* Title — Loomora" while the project has unsaved changes, "Title — Loomora" otherwise.
    private void UpdateTitle()
    {
        Title = (ProjectState.IsDirty ? "* " : "") + ProjectState.Title + " — Loomora";
    }

    public void Notify(string message)
    {
        NoticeBar.Message = message;
        NoticeBar.IsOpen = true;
    }

    // Selects a section of the navigation (by its tag) and shows its page.
    public void ShowSection(string tag)
    {
        NavigationViewItem? item = FindItem(Nav.MenuItems, tag) ?? FindItem(Nav.FooterMenuItems, tag);
        if (item != null)
            Nav.SelectedItem = item;
    }

    private static NavigationViewItem? FindItem(IEnumerable<object> items, string tag)
    {
        foreach (object entry in items)
        {
            if (entry is NavigationViewItem item && item.Tag as string == tag)
                return item;
        }
        return null;
    }

    public void ApplyTheme(ElementTheme theme)
    {
        Theme = theme;
        RootGrid.RequestedTheme = theme;
        ThemeChanged?.Invoke(theme);
    }

    private void AddAccelerator(VirtualKey key, string name)
    {
        KeyboardAccelerator accelerator = new KeyboardAccelerator
        {
            Key = key,
            Modifiers = VirtualKeyModifiers.Control,
        };
        accelerator.Invoked += (sender, args) =>
        {
            Notify("\"" + name + "\". " + Notice.Disclaimer);
            args.Handled = true;
        };
        RootGrid.KeyboardAccelerators.Add(accelerator);
    }

    private void Nav_SelectionChanged(NavigationView sender, NavigationViewSelectionChangedEventArgs args)
    {
        if (args.SelectedItemContainer?.Tag is string tag)
        {
            System.Type? page = Navigation.PageTypeOf(tag);
            if (page != null)
                // No entrance animation: the page is shown at once (a Frame animation adds about 0.4 s to every switch).
                ContentFrame.Navigate(page, null, new SuppressNavigationTransitionInfo());
            Nav.Header = Navigation.Find(tag)?.Title;
        }
    }
}
