// The AR placement window. Augmented reality placement is not available in this version (Session/Unavailable.cs,
// "positioning.ar"): no page opens this window, and it shows only that reason. It has no camera, no nail and no sample.
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Input;

namespace Loomora.WinUI.Prototype;

public sealed partial class ArSessionWindow : Window
{
    public ArSessionWindow()
    {
        InitializeComponent();
        // Applies the wheel turns that the touchpad driver posts to this window.
        PostedWheelRouter.Attach(this);
        Title = "Loomora: AR placement";
        ReasonText.Text = "Not available in this version. " + Unavailable.Find("positioning.ar")!.Reason;
        RootGrid.RequestedTheme = ShellWindow.Current?.Theme ?? ElementTheme.Default;
        ShellWindow.ThemeChanged += ApplyWindowTheme;
        Closed += (_, _) => ShellWindow.ThemeChanged -= ApplyWindowTheme;
    }

    private void ApplyWindowTheme(ElementTheme theme) => RootGrid.RequestedTheme = theme;

    private void CloseSession_Click(object sender, RoutedEventArgs e)
    {
        Close();
    }

    private void Escape_Invoked(KeyboardAccelerator sender, KeyboardAcceleratorInvokedEventArgs args)
    {
        args.Handled = true;
        Close();
    }
}
