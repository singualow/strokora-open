using System;
using Clipper2Lib;

namespace Strokora.GameBridge
{
    internal static class LassoRegion
    {
        private static bool Inside(Point64 point, Paths64 rings)
        {
            bool inside = false;
            foreach (var ring in rings) {
                var result = Clipper.PointInPolygon(point, ring);
                if (result == PointInPolygonResult.IsOn) return true;
                if (result == PointInPolygonResult.IsInside) inside = !inside;
            }
            return inside;
        }

        private static bool Touch(Point64 a, Point64 b, Point64 c, Point64 d)
        {
            if (Math.Max(a.X, b.X) < Math.Min(c.X, d.X) || Math.Max(c.X, d.X) < Math.Min(a.X, b.X) ||
                Math.Max(a.Y, b.Y) < Math.Min(c.Y, d.Y) || Math.Max(c.Y, d.Y) < Math.Min(a.Y, b.Y)) return false;
            return InternalClipper.CrossProductSign(a,b,c) * InternalClipper.CrossProductSign(a,b,d) <= 0 &&
                   InternalClipper.CrossProductSign(c,d,a) * InternalClipper.CrossProductSign(c,d,b) <= 0;
        }

        internal static bool HitsInk(Paths64 region, Rect64 bounds, Paths64 ink)
        {
            if (ink.Count == 0 || !bounds.Intersects(Clipper.GetBounds(ink))) return false;
            foreach (var ring in ink) {
                if (Inside(ring[0], region)) return true;
                foreach (var loop in region) {
                    for (int i = 0, j = ring.Count - 1; i < ring.Count; j = i++)
                        for (int k = 0, l = loop.Count - 1; k < loop.Count; l = k++)
                            if (Touch(ring[j], ring[i], loop[l], loop[k])) return true;
                }
            }
            foreach (var loop in region) if (Inside(loop[0], ink)) return true;
            return false;
        }
    }
}
