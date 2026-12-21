using System;
using System.IO;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.UI.ViewManagement;

namespace Loomora.WinUI.Prototype;

// The exploded views of a support, one image per layer, copied to Assets next to the executable (the build copies them from
// ui/assets/exploded-view). Each image highlights one layer with its number, except the plain one, which highlights none.
internal static class ExplodedView
{
    internal const string SupportFile = "overview-support.svg";
    internal const string ImageFile = "overview-image.svg";
    internal const string NailsFile = "overview-nails.svg";
    internal const string StringsFile = "overview-strings.svg";
    internal const string SpoolFile = "overview-spool.svg";
    internal const string PlainFile = "overview-plain.svg";

    // The path of an image in Assets, next to the executable.
    internal static string FilePath(string fileName) => Path.Combine(AppContext.BaseDirectory, "Assets", fileName);

    // The image of a file, for an Image control.
    internal static SvgImageSource Source(string fileName) => new SvgImageSource(new Uri(FilePath(fileName)));

    // The blink of an intro image when its tab opens: BlinkCount blinks, each BlinkPeriod long. The two pictures take turns,
    // the highlighted one for the first half of each blink and the plain one for the second half, so only one is shown at a time.
    internal const int BlinkCount = 3;
    internal static readonly TimeSpan BlinkPeriod = TimeSpan.FromMilliseconds(500);

    // Starts the blink of the two pictures, unless the system animations are off (Windows Settings, Accessibility, Animation effects).
    internal static void Blink(Image highlighted, Image plain)
    {
        PlanBlink(highlighted, plain, new UISettings().AnimationsEnabled)?.Begin();
    }

    // The blink of the two pictures as a storyboard that is not started, or null when the animations are off.
    internal static Storyboard? PlanBlink(Image highlighted, Image plain, bool animationsEnabled)
    {
        if (!animationsEnabled)
            return null;
        var blink = new Storyboard();
        blink.Children.Add(OpacityOverBlink(highlighted, 1, 0));
        blink.Children.Add(OpacityOverBlink(plain, 0, 1));
        return blink;
    }

    // The opacity of a picture over the blinks: first for the first half of each blink, second for the second half.
    private static DoubleAnimationUsingKeyFrames OpacityOverBlink(Image image, double first, double second)
    {
        var opacity = new DoubleAnimationUsingKeyFrames
        {
            Duration = new Duration(BlinkPeriod),
            RepeatBehavior = new RepeatBehavior { Type = RepeatBehaviorType.Count, Count = BlinkCount },
        };
        opacity.KeyFrames.Add(new DiscreteDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(TimeSpan.Zero), Value = first });
        opacity.KeyFrames.Add(new DiscreteDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(BlinkPeriod / 2), Value = second });
        opacity.KeyFrames.Add(new DiscreteDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(BlinkPeriod), Value = first });
        Storyboard.SetTarget(opacity, image);
        Storyboard.SetTargetProperty(opacity, nameof(UIElement.Opacity));
        return opacity;
    }
}
