using System;
using System.Threading;
using Clipper2Lib;
namespace Strokora.Drawing.Core {
public static class DrawingFootprint {
private const long ConCoordinateScale = 1000000;
        public static Paths64 Build(
            DrawingElement line,
            CancellationToken cancellationToken)
        {
            cancellationToken.ThrowIfCancellationRequested();
            if (!line.IsNormalized ||
                line.Points == null ||
                line.Points.Length == 0)
            {
                return new Paths64();
            }

            double aspect = Math.Abs(line.AspectRatio) < 0.000001
                ? DrawingElement.ConDefaultAspectRatio
                : line.AspectRatio;
            Path64 path = new Path64(line.Points.Length);
            foreach (DrawingPoint point in line.Points)
            {
                cancellationToken.ThrowIfCancellationRequested();
                path.Add(new Point64(
                    Math.Round(point.x * ConCoordinateScale),
                    Math.Round(
                        point.y / aspect * ConCoordinateScale)));
            }

            Paths64 result;
            switch (line.DrawElementType)
            {
                case 0:
                    if (path.Count < 2)
                        return new Paths64();
                    double lineRadius = BrushRadius(line) *
                                        ConCoordinateScale;
                    result = Clipper.InflatePaths(
                        new Paths64 {path},
                        Math.Max(1.0, lineRadius),
                        JoinType.Round,
                        EndType.Round,
                        2.0,
                        24.0);
                    break;
                case 1:
                    result = new Paths64
                    {
                        BuildCircle(
                            path[0],
                            Math.Max(
                                1.0,
                                BrushRadius(line) *
                                ConCoordinateScale),
                            cancellationToken)
                    };
                    break;
                case 2:
                case 3:
                    if (path.Count < 3)
                        return new Paths64();
                    result = new Paths64 {path};
                    break;
                default:
                    return new Paths64();
            }

            Paths64 union = Clipper.Union(
                result, FillRule.NonZero);
            cancellationToken.ThrowIfCancellationRequested();
            return union;
        }

        private static double BrushRadius(DrawingElement line)
        {
            double widthScale = line.ScaleFactorWidth;
            if (widthScale <= 0.0)
                widthScale = 1.0;
            return line.BrushSize * widthScale / 200.0;
        }

        private static Path64 BuildCircle(
            Point64 center,
            double radius,
            CancellationToken cancellationToken)
        {
            const int ConSegments = 24;
            Path64 circle = new Path64(ConSegments);
            for (int index = 0; index < ConSegments; ++index)
            {
                cancellationToken.ThrowIfCancellationRequested();
                double angle =
                    Math.PI * 2.0 * index / ConSegments;
                circle.Add(new Point64(
                    center.X +
                    Math.Round(Math.Cos(angle) * radius),
                    center.Y +
                    Math.Round(Math.Sin(angle) * radius)));
            }
            return circle;
        }

}
}
