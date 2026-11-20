// Main window of the prototype: navigation pane, notice bar and the page frame.
using System;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;

namespace Loomora.WinUI.Prototype;

public sealed partial class ShellWindow : Window
{
    public static new ShellWindow? Current { get; private set; }

    public ElementTheme Theme { get; private set; } = ElementTheme.Default;

    // Raised when the theme changes, so that the open secondary windows follow it.
    public static event Action<ElementTheme>? ThemeChanged;

    public ShellWindow()
    {
        InitializeComponent();
        Current = this;
        Title = "Loomora";
        AppWindow.Resize(new Windows.Graphics.SizeInt32(1180, 780));
        AddAccelerator(VirtualKey.N, "New project");
        AddAccelerator(VirtualKey.O, "Open project");
        AddAccelerator(VirtualKey.S, "Save project");
        AddAccelerator(VirtualKey.P, "Print");
        Nav.SelectedItem = ProjectItem;
    }

    public void Notify(string message)
    {
        NoticeBar.Message = message;
        NoticeBar.IsOpen = true;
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
                ContentFrame.Navigate(page);
        }
    }
}
