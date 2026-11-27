// A PNG as an image the controls show: the thumbnails of the pictures, of the results and of the recent projects.
using System;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Storage.Streams;

namespace Loomora.WinUI.Services;

internal static class PngSource
{
    // Decodes `png` (null when there is none, or when it cannot be decoded: a row then keeps its generic icon).
    public static async Task<ImageSource?> DecodeAsync(byte[]? png)
    {
        if (png == null || png.Length == 0)
            return null;
        try
        {
            using var stream = new InMemoryRandomAccessStream();
            await stream.WriteAsync(png.AsBuffer());
            stream.Seek(0);
            var bitmap = new BitmapImage();
            await bitmap.SetSourceAsync(stream);
            return bitmap;
        }
        catch (Exception)
        {
            return null;
        }
    }
}
