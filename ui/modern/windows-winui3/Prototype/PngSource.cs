// The image of a PNG held in memory, for an Image of a list row or of the stage. FromPng returns the BitmapImage at once
// and decodes the bytes in the background, so the Image is empty until the decode ends. DecodeAsync returns the
// BitmapImage only once it is decoded, for an Image that keeps its previous picture until the new one can draw. Both
// must be called on the UI thread (a binding does). A PNG that cannot be decoded leaves the image empty: the row keeps
// its placeholder behind it.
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

    // The decoded image of a PNG, or null when the bytes are not an image.
    public static async Task<BitmapImage?> DecodeAsync(byte[] png)
    {
        var bitmap = new BitmapImage();
        return await LoadAsync(bitmap, png) ? bitmap : null;
    }

    // True when the bitmap decoded the bytes.
    private static async Task<bool> LoadAsync(BitmapImage bitmap, byte[] png)
    {
        try
        {
            using var stream = new InMemoryRandomAccessStream();
            await stream.WriteAsync(png.AsBuffer());
            stream.Seek(0);
            await bitmap.SetSourceAsync(stream);
            return true;
        }
        catch (Exception)
        {
            // not an image: left empty
            return false;
        }
    }
}
