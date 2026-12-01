// The Size slider of the Composition tab (spec 007, FR-013, contracts/ui-composition.md): the size of the picture, from 5 % to
// 2000 %, on a logarithmic scale. The handle holds log10 of the size, so an equal move of the handle is an equal ratio, and 100 %
// is at the middle of the slider. The thumb tooltip and the automation value (what assistive technology reads) give the size in
// percent.
using System;
using System.Globalization;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Automation.Provider;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Data;

namespace Loomora.WinUI.Prototype;

// The scale of the Size slider: a size in percent to the slider's value (log10 of the size), and back.
public static class SizeScale
{
    // The maximum is the inverse of the minimum, so that 100 % is at the middle of the logarithmic scale.
    public const double MinPercent = 5;
    public const double MaxPercent = 2000;

    // One step of the handle, in log10: about 2.3 % of the size. The large step (Page Up and Page Down) is a ratio of about 1.26.
    public const double StepLog10 = 0.01;
    public const double LargeStepLog10 = 0.1;

    public static double ToSlider(double percent) => Math.Log10(percent);

    public static double ToPercent(double value) => Math.Pow(10, value);
}

// The Slider of the size. Its value is the log10 of the size (SizeScale); its automation peer reports the size in percent.
public sealed class SizeSlider : Slider
{
    public SizeSlider()
    {
        // The maximum is set first, so that the minimum is valid (a slider's default maximum is 10).
        Maximum = SizeScale.ToSlider(SizeScale.MaxPercent);
        Minimum = SizeScale.ToSlider(SizeScale.MinPercent);
        StepFrequency = SizeScale.StepLog10;
        LargeChange = SizeScale.LargeStepLog10;
        ThumbToolTipValueConverter = new PercentConverter();
    }

    protected override AutomationPeer OnCreateAutomationPeer() => new SizeSliderAutomationPeer(this);

    // The thumb tooltip: the size in percent, from the logarithm the slider holds.
    private sealed class PercentConverter : IValueConverter
    {
        public object Convert(object value, Type targetType, object parameter, string language) =>
            SizeScale.ToPercent((double)value).ToString("0", CultureInfo.InvariantCulture) + " %";

        public object ConvertBack(object value, Type targetType, object parameter, string language) =>
            throw new NotSupportedException();
    }
}

// The automation peer of the Size slider. Its range value pattern is the size in percent (SizeRange), not the logarithm.
public sealed class SizeSliderAutomationPeer : SliderAutomationPeer
{
    private readonly SizeRange _range;

    public SizeSliderAutomationPeer(SizeSlider owner)
        : base(owner)
    {
        _range = new SizeRange(owner);
    }

    protected override object GetPatternCore(PatternInterface patternInterface) =>
        patternInterface == PatternInterface.RangeValue ? _range : base.GetPatternCore(patternInterface);
}

// The range value pattern of the Size slider: the value, the bounds and the changes are in percent.
public sealed class SizeRange : IRangeValueProvider
{
    private readonly SizeSlider _slider;

    public SizeRange(SizeSlider slider)
    {
        _slider = slider;
    }

    public double Value => SizeScale.ToPercent(_slider.Value);

    public bool IsReadOnly => false;

    public double Minimum => SizeScale.MinPercent;

    public double Maximum => SizeScale.MaxPercent;

    // The changes of one step of the handle, as a ratio of the current size.
    public double SmallChange => Value * (Math.Pow(10, SizeScale.StepLog10) - 1);

    public double LargeChange => Value * (Math.Pow(10, SizeScale.LargeStepLog10) - 1);

    public void SetValue(double value)
    {
        if (!double.IsFinite(value))
            throw new ArgumentException("The size must be a finite number of percent.", nameof(value));
        _slider.Value = SizeScale.ToSlider(Math.Clamp(value, SizeScale.MinPercent, SizeScale.MaxPercent));
    }
}
