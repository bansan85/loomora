using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class SettingsPage : Page
{
    public SettingsPage()
    {
        InitializeComponent();
        Notice.WireAll(this);
    }

    // Index 0 follows Windows (default), 1 light, 2 dark. Applies to the main window at once.
    private void ThemeChoice_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        ElementTheme theme = ((RadioButtons)sender).SelectedIndex switch
        {
            1 => ElementTheme.Light,
            2 => ElementTheme.Dark,
            _ => ElementTheme.Default,
        };
        ShellWindow.Current?.ApplyTheme(theme);
    }
}
