// The shape of a support as the shape configuration panel reads it: the shape name, its sizes in mm and its details.
using System;
using System.Globalization;

namespace Loomora.WinUI.Prototype;

// The parameters of the shapes. Each shape reads only its own; the others ignore them. The backend resolves the outline
// (SupportStore.Resolve, loomora_shape_resolve); these values are what the panel shows and what it sends.
internal sealed record ShapeDetails(
    int Sides = 5,                // regular polygon: 3 to 50
    int Points = 5,               // star: 4 to 50
    double InnerPercent = 50,     // star: inner radius, % of the outer radius
    int Petals = 3,               // clover, clover with a central disc: 3 to 20
    double CrescentPercent = 80,  // crescent: radius of the inner circle, % of the outer radius
    double OffsetPercent = 50,    // crescent: offset of the inner circle, % of the outer radius
    double CornerPercent = 0,     // rectangle, square: corner radius, % of the shorter side (0 to 50)
    double Exponent = 1,          // drop: m of x = sin t·sin^m(t/2), y = -cos t (0.5 to 50)
    double PetalWidthPercent = 26.8, // clover, clover with a central disc: width of a petal at half its length, % of the radius (1 to 100)
    double DiscPercent = 100.0 / 3)  // clover with a central disc: radius of the central disc, % of the radius (1 to 99)
{
    // The petal width of a clover saved without one: the petals of the former construction, whose width at half the length
    // is tan(pi / (4 n)) of the radius, for n petals.
    public static double FormerPetalWidth(int petals) => 100 * Math.Tan(Math.PI / (4.0 * petals));
}

internal sealed record ShapeSpec(string Shape, double WidthMm, double HeightMm, ShapeDetails Details)
{
    // The short description of the shape: its name and its size, "Circle 200 mm" or "Rectangle 200 × 120 mm". It is the default
    // name of a new support and the shape in the summary of a composition. A size has at most one decimal.
    public string Description
    {
        get
        {
            string width = WidthMm.ToString("0.#", CultureInfo.InvariantCulture);
            if (Math.Abs(WidthMm - HeightMm) < 1e-9)
                return Shape + " " + width + " mm";
            return Shape + " " + width + " × " + HeightMm.ToString("0.#", CultureInfo.InvariantCulture) + " mm";
        }
    }
}
