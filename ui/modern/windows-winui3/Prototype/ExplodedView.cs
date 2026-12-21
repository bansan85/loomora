using System;
using System.IO;
using Microsoft.UI.Xaml.Media.Imaging;

namespace Loomora.WinUI.Prototype;

// The exploded views of a support, one image per layer, copied to Assets next to the executable (the build copies them from
// ui/assets/exploded-view). Each image highlights one layer with its number.
internal static class ExplodedView
{
    internal const string SupportFile = "overview-support.svg";
    internal const string ImageFile = "overview-image.svg";
    internal const string NailsFile = "overview-nails.svg";
    internal const string StringsFile = "overview-strings.svg";
    internal const string SpoolFile = "overview-spool.svg";

    // The path of an image in Assets, next to the executable.
    internal static string FilePath(string fileName) => Path.Combine(AppContext.BaseDirectory, "Assets", fileName);

    // The image of a file, for an Image control.
    internal static SvgImageSource Source(string fileName) => new SvgImageSource(new Uri(FilePath(fileName)));
}
