// The picture of a PNG held in memory, for an Image of a list row. The BitmapImage is returned at once and decodes
// the bytes in the background; it must be created on the UI thread (a binding does). A PNG that cannot be decoded
// leaves the picture empty: the row keeps its placeholder behind it.
using System;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Storage.Streams;

namespace Loomora.WinUI.Prototype;

internal static class PngSource
{
    public static BitmapImage FromPng(byte[] png)
    {
        var bitmap = new BitmapImage();
        _ = LoadAsync(bitmap, png);
        return bitmap;
    }

    private static async Task LoadAsync(BitmapImage bitmap, byte[] png)
    {
        try
        {
            using var stream = new InMemoryRandomAccessStream();
            await stream.WriteAsync(png.AsBuffer());
            stream.Seek(0);
            await bitmap.SetSourceAsync(stream);
        }
        catch (Exception)
        {
            // not a picture: left empty
        }
    }
}
