using System;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;

namespace Loomora.WinUI.Prototype;

// The zoom strip of a stage that has a StageView: the zoom it shows, and one button each to zoom out, zoom in and go back to the
// base view. The strip holds no view: the stage reacts to the three requests, then gives the new zoom to Show. The stage puts it
// at the top right of its canvas (PlaceTopRight). Thread affinity: the UI thread.
internal sealed partial class StageZoomTools : UserControl
{
    private string _idPrefix = string.Empty;

    public StageZoomTools()
    {
        InitializeComponent();
        // A press on a button is the button's, not the start of a drag of the view, even if the button leaves it unhandled.
        AddHandler(PointerPressedEvent, new PointerEventHandler((sender, e) => e.Handled = true), true);
    }

    // Raised by the buttons: one step of zoom out, one step of zoom in, and the reset of the view.
    public event EventHandler? ZoomOutRequested;

    public event EventHandler? ZoomInRequested;

    public event EventHandler? ResetRequested;

    // The prefix of the automation ids of the strip's elements, the page's own ("supports"): "<prefix>.stage-zoom-text",
    // "<prefix>.zoom-out-button", "<prefix>.zoom-in-button" and "<prefix>.reset-view-button".
    public string IdPrefix
    {
        get => _idPrefix;
        set
        {
            _idPrefix = value;
            AutomationProperties.SetAutomationId(ZoomText, value + ".stage-zoom-text");
            AutomationProperties.SetAutomationId(ZoomOutButton, value + ".zoom-out-button");
            AutomationProperties.SetAutomationId(ZoomInButton, value + ".zoom-in-button");
            AutomationProperties.SetAutomationId(ResetViewButton, value + ".reset-view-button");
        }
    }

    // Shows or hides the zoom text. A stage preview hides it and keeps the buttons.
    public bool ShowZoomText
    {
        set => ZoomText.Visibility = value ? Visibility.Visible : Visibility.Collapsed;
    }

    // Shows the zoom of the view (1 is 100 %), rounded to a whole percent.
    public void Show(double zoom) =>
        ZoomText.Text = (zoom * 100).ToString("0", System.Globalization.CultureInfo.InvariantCulture) + " %";

    // Puts the strip at the top right of a stage of `stageWidth` px, under the top ruler and clear of the left one.
    public void PlaceTopRight(double stageWidth)
    {
        Measure(new Windows.Foundation.Size(double.PositiveInfinity, double.PositiveInfinity));
        Microsoft.UI.Xaml.Controls.Canvas.SetLeft(this, Math.Max(MmRulers.LeftPx, stageWidth - DesiredSize.Width - 8));
        Microsoft.UI.Xaml.Controls.Canvas.SetTop(this, MmRulers.TopPx + 8);
    }

    private void ZoomOut_Click(object sender, RoutedEventArgs e) => ZoomOutRequested?.Invoke(this, EventArgs.Empty);

    private void ZoomIn_Click(object sender, RoutedEventArgs e) => ZoomInRequested?.Invoke(this, EventArgs.Empty);

    private void ResetView_Click(object sender, RoutedEventArgs e) => ResetRequested?.Invoke(this, EventArgs.Empty);
}
