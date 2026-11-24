// AR placement session window: a sample nail, its distances and the pose error.
// The camera is a placeholder; nothing is read, computed, sent or saved. The window is not opened by any page: the
// augmented reality group is unavailable in this version (Session/Unavailable.cs, "positioning.ar").
using System;
using System.Globalization;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;

namespace Loomora.WinUI.Prototype;

public sealed partial class ArSessionWindow : Window
{
    private const int NailCount = 200;
    private const int FirstNail = 12;
    private const double ProtrusionMm = 2.0; // sample value

    private int _nail = FirstNail;

    public ArSessionWindow()
    {
        InitializeComponent();
        Title = "Loomora: AR placement (sample)";
        RootGrid.RequestedTheme = ShellWindow.Current?.Theme ?? ElementTheme.Default;
        ShellWindow.ThemeChanged += ApplyWindowTheme;
        Closed += (_, _) => ShellWindow.ThemeChanged -= ApplyWindowTheme;
        ShowNail();
    }

    private void ApplyWindowTheme(ElementTheme theme) => RootGrid.RequestedTheme = theme;

    private void ShowNail()
    {
        (double x, double y) = Position(_nail);
        CurrentNailText.Text = "Nail " + _nail + " of " + NailCount;
        XText.Text = "x: " + Mm(x);
        YText.Text = "y: " + Mm(y);
        DiameterText.Text = "Diameter: " + Mm(RowOf(_nail).Diameter);
        ProtrusionText.Text = "Protrusion: " + Mm(ProtrusionMm);

        // The two nearest driven nails are the two nails before the current one on the ring.
        int first = Wrap(_nail - 1);
        int second = Wrap(_nail - 2);
        NearestText.Text = "Nearest driven nail: " + first + ", " + Mm(Distance(_nail, first)) + " away";
        SecondNearestText.Text = "Second nearest driven nail: " + second + ", " + Mm(Distance(_nail, second)) + " away";
    }

    private static int Wrap(int nail)
    {
        return ((nail - 1) % NailCount + NailCount) % NailCount + 1;
    }

    // The sample nails of SampleData are reused, so that the nail numbers match the other pages.
    private static NailRow RowOf(int nail)
    {
        return SampleData.Nails[(nail - 1) % SampleData.Nails.Count];
    }

    private static (double X, double Y) Position(int nail)
    {
        NailRow row = RowOf(nail);
        return (row.X, row.Y);
    }

    private static double Distance(int a, int b)
    {
        (double ax, double ay) = Position(a);
        (double bx, double by) = Position(b);
        return Math.Sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by));
    }

    private static string Mm(double value)
    {
        return Math.Round(value, 1).ToString("0.0", CultureInfo.InvariantCulture) + " mm";
    }

    private void PreviousNail_Click(object sender, RoutedEventArgs e)
    {
        _nail = Wrap(_nail - 1);
        ShowNail();
    }

    private void NextNail_Click(object sender, RoutedEventArgs e)
    {
        _nail = Wrap(_nail + 1);
        ShowNail();
    }

    // Buttons without own behaviour: the notice says why, with the reason of the feature, in this window.
    private void Notice_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button button)
        {
            NoticeBar.Message = "\"" + Notice.NameOf(button) + "\". " + Unavailable.Find("positioning.ar")!.Reason;
            NoticeBar.IsOpen = true;
        }
    }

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
