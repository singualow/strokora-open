using System;
using System.Collections.Generic;
using Clipper2Lib;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class FillStrokeGeometry
    {
        private const double ConScale = 10000000000000, ConMiterLimit = 4;

        private readonly struct Point
        {
            internal readonly double X, Y;
            internal Point(double x, double y) { X = x; Y = y; }
            public static Point operator +(Point a, Point b) => new Point(a.X + b.X, a.Y + b.Y);
            public static Point operator -(Point a, Point b) => new Point(a.X - b.X, a.Y - b.Y);
            public static Point operator *(Point a, double b) => new Point(a.X * b, a.Y * b);
        }

        private readonly struct Sample
        {
            internal readonly Point Position;
            internal readonly double Radius;
            internal Sample(Point position, double radius) { Position = position; Radius = radius; }
        }

        internal static bool Contains(List<SerializableV2[]> rings, Vector2 point)
        {
            int winding = 0;
            foreach (var ring in rings)
            {
                var a = ring[ring.Length - 1];
                foreach (var b in ring)
                {
                    double cross = (b.x - (double)a.x) * (point.y - (double)a.y) - (b.y - (double)a.y) * (point.x - (double)a.x);
                    if (cross == 0 && point.x >= Math.Min(a.x,b.x) && point.x <= Math.Max(a.x,b.x) &&
                        point.y >= Math.Min(a.y,b.y) && point.y <= Math.Max(a.y,b.y)) return true;
                    if (a.y <= point.y && b.y > point.y && cross > 0) ++winding;
                    else if (a.y > point.y && b.y <= point.y && cross < 0) --winding;
                    a = b;
                }
            }
            return winding != 0;
        }

        internal static List<SerializableV2[]> Read(Polyline renderer, Matrix4x4 matrix, double extent)
        {
            Validate(renderer,extent);
            return Build(renderer.points,renderer.Thickness,renderer.Closed,renderer.Joins,renderer.ScaleMode,matrix,extent);
        }

        internal static void Validate(Polyline renderer,double extent)
        {
            if (renderer == null || renderer.points == null ||
                renderer.Geometry != PolylineGeometry.Flat2D || renderer.ThicknessSpace != ThicknessSpace.Meters ||
                !Finite(renderer.Thickness) || renderer.Thickness < 0 || !Finite(extent) || extent <= 0)
                throw new InvalidOperationException("Invalid native fill stroke.");
            if (renderer.Joins != PolylineJoins.Simple && renderer.Joins != PolylineJoins.Round &&
                renderer.Joins != PolylineJoins.Miter && renderer.Joins != PolylineJoins.Bevel)
                throw new InvalidOperationException("Unsupported native fill stroke join.");
            if (renderer.ScaleMode != ScaleMode.Uniform && renderer.ScaleMode != ScaleMode.Coordinate)
                throw new InvalidOperationException("Unsupported native fill stroke scale mode.");

        }

        internal static List<SerializableV2[]> Build(IList<PolylinePoint> input,float thickness,bool closed,PolylineJoins joins,
            ScaleMode scaleMode, Matrix4x4 matrix,double extent)
        {
            var samples = new List<Sample>(input.Count);
            foreach (var point in input)
            {
                if (!Finite(point.point.x) || !Finite(point.point.y) || !Finite(point.thickness) || point.thickness < 0)
                    throw new InvalidOperationException("Invalid native fill stroke point.");
                var sample = new Sample(new Point(point.point.x, point.point.y),
                    thickness * (double)point.thickness * 0.5);
                if (samples.Count != 0 && Same(samples[samples.Count - 1].Position, sample.Position))
                {
                    if (sample.Radius > samples[samples.Count - 1].Radius) samples[samples.Count - 1] = sample;
                }
                else samples.Add(sample);
            }
            var result = new List<SerializableV2[]>();
            closed = closed && input.Count > 2;
            if (closed && samples.Count > 1 && Same(samples[0].Position, samples[samples.Count - 1].Position))
                samples.RemoveAt(samples.Count - 1);
            if (samples.Count < 2 || thickness == 0) return result;

            Vector3 origin = matrix.MultiplyPoint3x4(new Vector3(0, 0, 0));
            Vector3 x = matrix.MultiplyPoint3x4(new Vector3(1, 0, 0));
            Vector3 y = matrix.MultiplyPoint3x4(new Vector3(0, 1, 0));
            var axisX = new Point(x.x - (double)origin.x, x.y - (double)origin.y);
            var axisY = new Point(y.x - (double)origin.x, y.y - (double)origin.y);
            if (!Finite(origin.x) || !Finite(origin.y) || !Finite(axisX.X) || !Finite(axisX.Y) ||
                !Finite(axisY.X) || !Finite(axisY.Y))
                throw new InvalidOperationException("Invalid native fill stroke transform.");
            if (scaleMode == ScaleMode.Coordinate)
            {
                var world = new List<Sample>(samples.Count);
                foreach (var sample in samples)
                {
                    var point = new Point(origin.x + axisX.X * sample.Position.X + axisY.X * sample.Position.Y,
                        origin.y + axisX.Y * sample.Position.X + axisY.Y * sample.Position.Y);
                    if (world.Count == 0 || !Same(world[world.Count - 1].Position, point))
                        world.Add(new Sample(point, sample.Radius));
                    else if (sample.Radius > world[world.Count - 1].Radius)
                        world[world.Count - 1] = new Sample(point, sample.Radius);
                }
                if (closed && world.Count > 1 && Same(world[0].Position, world[world.Count - 1].Position))
                    world.RemoveAt(world.Count - 1);
                samples = world;
                if (samples.Count < 2) return result;
                origin = new Vector3(0, 0, 0); axisX = new Point(1, 0); axisY = new Point(0, 1);
            }
            else if (Cross(axisX, axisY) == 0) return result;
            double a = Dot(axisX, axisX), b = Dot(axisY, axisY), c = Dot(axisX, axisY);
            double maximumScale = Math.Sqrt((a + b + Math.Sqrt((a - b) * (a - b) + 4 * c * c)) * 0.5);
            double scale = ConScale / extent;
            var primitives = new Paths64();
            int edgeCount = closed ? samples.Count : samples.Count - 1;
            var directions = new Point[edgeCount];
            var normals = new Point[edgeCount];
            for (int i = 0; i < edgeCount; ++i)
            {
                directions[i] = Unit(samples[(i + 1) % samples.Count].Position - samples[i].Position);
                normals[i] = new Point(-directions[i].Y, directions[i].X);
            }

            if (joins == PolylineJoins.Simple)
            {
                var offsets = new Point[samples.Count];
                for (int i = 0; i < samples.Count; ++i)
                {
                    Point normal;
                    if (!closed && i == 0) normal = normals[0];
                    else if (!closed && i == samples.Count - 1) normal = normals[edgeCount - 1];
                    else
                    {
                        Point incoming = normals[(i + edgeCount - 1) % edgeCount], outgoing = normals[i % edgeCount];
                        normal = incoming + outgoing;
                        normal = Dot(normal, normal) == 0 ? outgoing : Unit(normal);
                    }
                    offsets[i] = normal * samples[i].Radius;
                }
                for (int i = 0; i < edgeCount; ++i)
                {
                    int next = (i + 1) % samples.Count;
                    Add(samples[i].Position + offsets[i], samples[next].Position + offsets[next],
                        samples[next].Position - offsets[next], samples[i].Position - offsets[i]);
                }
            }
            else
            {
                for (int i = 0; i < edgeCount; ++i)
                {
                    int next = (i + 1) % samples.Count;
                    Point first = normals[i] * samples[i].Radius, last = normals[i] * samples[next].Radius;
                    Add(samples[i].Position + first, samples[next].Position + last,
                        samples[next].Position - last, samples[i].Position - first);
                }
                int begin = closed ? 0 : 1, end = closed ? samples.Count : samples.Count - 1;
                for (int i = begin; i < end; ++i)
                {
                    int previous = (i + edgeCount - 1) % edgeCount, next = i % edgeCount;
                    Point center = samples[i].Position;
                    double radius = samples[i].Radius, turn = Cross(directions[previous], directions[next]);
                    if (radius == 0) continue;
                    if (turn == 0)
                    {
                        if (joins == PolylineJoins.Round && Dot(directions[previous], directions[next]) < 0)
                            AddArc(center, radius, new Point(radius, 0), Math.PI * 2);
                        continue;
                    }
                    double side = turn > 0 ? -1 : 1;
                    Point first = normals[previous] * (radius * side), last = normals[next] * (radius * side);
                    if (joins == PolylineJoins.Round)
                        AddArc(center, radius, first, Math.Atan2(Cross(first, last), Dot(first, last)), last);
                    else if (joins == PolylineJoins.Miter)
                    {
                        double denominator = 1 + Dot(directions[previous], directions[next]);
                        Point miter = denominator > 0
                            ? (normals[previous] + normals[next]) * (radius * side / denominator) : default;
                        if (denominator > 0 && Dot(miter, miter) <= radius * radius * ConMiterLimit * ConMiterLimit)
                            Add(center, center + first, center + miter, center + last);
                        else Add(center, center + first, center + last);
                    }
                    else Add(center, center + first, center + last);
                }
            }
            if (primitives.Count == 0) return result;
            var union = new Paths64();
            var clipper = new Clipper64();
            clipper.AddSubject(primitives);
            if (!clipper.Execute(ClipType.Union, FillRule.NonZero, union))
                throw new InvalidOperationException("Native fill stroke union failed.");
            foreach (var path in union)
            {
                Path64 ring = Clipper.TrimCollinear(path);
                if (ring.Count < 3) continue;
                var points = new SerializableV2[ring.Count];
                for (int i = 0; i < ring.Count; ++i)
                    points[i] = new SerializableV2((float)(ring[i].X / scale), (float)(ring[i].Y / scale));
                result.Add(points);
            }
            return result;

            void Add(params Point[] points)
            {
                var path = new Path64(points.Length);
                foreach (var point in points)
                {
                    var value = new Point64(checked((long)Math.Round((origin.x + axisX.X * point.X + axisY.X * point.Y) * scale)),
                        checked((long)Math.Round((origin.y + axisX.Y * point.X + axisY.Y * point.Y) * scale)));
                    if (path.Count == 0 || path[path.Count - 1] != value) path.Add(value);
                }
                if (path.Count < 3 || Clipper.Area(path) == 0) return;
                if (!Clipper.IsPositive(path)) path.Reverse();
                primitives.Add(path);
            }

            void AddArc(Point center, double radius, Point first, double angle, Point? last = null)
            {
                int count = Math.Max(1, (int)Math.Ceiling(
                    VectorFillSolver.CircleSegments(radius * maximumScale, extent) * Math.Abs(angle) / (Math.PI * 2)));
                double start = Math.Atan2(first.Y, first.X);
                var points = new Point[count + 2];
                points[0] = center; points[1] = center + first;
                for (int i = 1; i < count; ++i)
                {
                    double current = start + angle * i / count;
                    points[i + 1] = center + new Point(Math.Cos(current), Math.Sin(current)) * radius;
                }
                double finish = start + angle;
                points[count + 1] = center + (last ?? new Point(Math.Cos(finish), Math.Sin(finish)) * radius);
                Add(points);
            }
        }

        private static bool Finite(double value) => !double.IsNaN(value) && !double.IsInfinity(value);
        private static bool Same(Point a, Point b) => a.X == b.X && a.Y == b.Y;
        private static double Dot(Point a, Point b) => a.X * b.X + a.Y * b.Y;
        private static double Cross(Point a, Point b) => a.X * b.Y - a.Y * b.X;
        private static Point Unit(Point value) => value * (1 / Math.Sqrt(Dot(value, value)));
    }
}
