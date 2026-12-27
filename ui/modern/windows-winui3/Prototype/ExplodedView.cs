using System;
using System.IO;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.UI.ViewManagement;

namespace Loomora.WinUI.Prototype;

// The exploded views of a support, copied to Assets next to the executable (the build copies them from ui/assets/exploded-view).
// Each overview-<layer>.svg is an overlay that draws only its layer in blue, on a transparent background. It lays over
// overview-plain.svg, the base picture where every layer is muted and always shown.
internal static class ExplodedView
{
    internal const string SupportFile = "overview-support.svg";
    internal const string ImageFile = "overview-image.svg";
    internal const string StringsFile = "overview-strings.svg";
    internal const string SpoolFile = "overview-spool.svg";
    internal const string PlainFile = "overview-plain.svg";

    // The path of an image in Assets, next to the executable.
    internal static string FilePath(string fileName) => Path.Combine(AppContext.BaseDirectory, "Assets", fileName);

    // The image of a file, for an Image control.
    internal static SvgImageSource Source(string fileName) => new SvgImageSource(new Uri(FilePath(fileName)));

    // The blink of an intro image when its tab opens: BlinkCount blinks, each BlinkPeriod long. The highlighted overlay is shown
    // for the first half of each blink and hidden for the second half. The plain picture under it is not animated.
    internal const int BlinkCount = 3;
    internal static readonly TimeSpan BlinkPeriod = TimeSpan.FromMilliseconds(500);

    // Starts the blink of the highlighted overlay, unless the system animations are off (Windows Settings, Accessibility, Animation effects).
    internal static void Blink(Image highlighted, Image plain)
    {
        PlanBlink(highlighted, plain, new UISettings().AnimationsEnabled)?.Begin();
    }

    // The blink of the highlighted overlay as a storyboard that is not started, or null when the animations are off. The plain
    // picture is the base under the overlay and is not animated.
    internal static Storyboard? PlanBlink(Image highlighted, Image plain, bool animationsEnabled)
    {
        if (!animationsEnabled)
            return null;
        var blink = new Storyboard();
        blink.Children.Add(OpacityOverBlink(highlighted));
        return blink;
    }

    // The opacity of the highlighted overlay over the blinks: 1 for the first half of each blink, 0 for the second half. It ends
    // at 1, so the highlight stays visible when the blinks are over.
    private static DoubleAnimationUsingKeyFrames OpacityOverBlink(Image image)
    {
        var opacity = new DoubleAnimationUsingKeyFrames
        {
            Duration = new Duration(BlinkPeriod),
            RepeatBehavior = new RepeatBehavior { Type = RepeatBehaviorType.Count, Count = BlinkCount },
        };
        opacity.KeyFrames.Add(new DiscreteDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(TimeSpan.Zero), Value = 1 });
        opacity.KeyFrames.Add(new DiscreteDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(BlinkPeriod / 2), Value = 0 });
        opacity.KeyFrames.Add(new DiscreteDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(BlinkPeriod), Value = 1 });
        Storyboard.SetTarget(opacity, image);
        Storyboard.SetTargetProperty(opacity, nameof(UIElement.Opacity));
        return opacity;
    }
}
