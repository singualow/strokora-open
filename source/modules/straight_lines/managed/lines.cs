using System;
using System.Collections.Generic;
using System.Reflection;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class StraightLineGeometry
    {
        private const float ConMinimumLength = 0.000001f;

        internal static bool Project(IList<Vector3> points)
        {
            if (points == null)
                return false;
            if (points.Count < 2)
                return true;

            for (int index = 0; index < points.Count; ++index)
            {
                if (!IsFinite(points[index]))
                    return false;
            }

            float totalLength = 0f;
            for (int index = 1; index < points.Count; ++index)
            {
                totalLength += Vector3.Distance(
                    points[index - 1], points[index]);
            }
            if (float.IsNaN(totalLength) ||
                float.IsInfinity(totalLength))
            {
                return false;
            }
            if (totalLength <= ConMinimumLength)
                return true;

            Vector3 start = points[0];
            Vector3 end = points[points.Count - 1];
            Vector3 previous = start;
            float travelled = 0f;
            for (int index = 1; index < points.Count - 1; ++index)
            {
                Vector3 current = points[index];
                travelled += Vector3.Distance(previous, current);
                previous = current;
                points[index] = Vector3.Lerp(
                    start,
                    end,
                    Mathf.Clamp01(travelled / totalLength));
            }
            return true;
        }

        internal static PolylinePoint UseBrushThickness(
            PolylinePoint point)
        {
            point.thickness = 1f;
            return point;
        }

        private static bool IsFinite(Vector3 point)
        {
            return !float.IsNaN(point.x) &&
                   !float.IsInfinity(point.x) &&
                   !float.IsNaN(point.y) &&
                   !float.IsInfinity(point.y) &&
                   !float.IsNaN(point.z) &&
                   !float.IsInfinity(point.z);
        }
    }

    internal static class StraightLineBridge
    {
        private static readonly FieldInfo LineInProgressField =
            ReflectionHelper.FindField(
                typeof(DrawModule), "LineInProgress", typeof(global::DrawableLine));
        private static readonly List<Vector3> ProjectedPoints =
            new List<Vector3>();
        private static WeakReference<DrawableLine> _ownedStroke;
        private static WeakReference<Polyline> _processedPolyline;
        private static int _processedCount = -1;

        public static bool BindingsReady() => LineInProgressField != null;

        internal static bool OwnsStroke(DrawableLine line) => _ownedStroke != null &&
            _ownedStroke.TryGetTarget(out var owned) && ReferenceEquals(owned, line);

        public static bool Begin(DrawModule drawModule)
        {
            Reset();
            DrawableLine line = CurrentLine(drawModule);
            if (line == null)
                return false;

            LinePressure nativePressure =
                line.GetComponent<LinePressure>();
            if (nativePressure != null)
                nativePressure.enabled = false;

            line.SetBrushSize(line.BrushSize);
            if (line.PolylineRenderer == null)
                return false;

            _ownedStroke = new WeakReference<DrawableLine>(line);
            return true;
        }

        public static bool Straighten(DrawModule drawModule)
        {
            DrawableLine line = CurrentLine(drawModule);
            Polyline polyline = line == null
                ? null
                : line.PolylineRenderer;
            if (polyline == null || polyline.points == null || !OwnsStroke(line))
            {
                Reset();
                return false;
            }
            int count = polyline.points.Count;
            if (_processedCount == count && _processedPolyline != null &&
                _processedPolyline.TryGetTarget(out var processed) && ReferenceEquals(processed, polyline))
                return true;

            ProjectedPoints.Clear();
            foreach (PolylinePoint point in polyline.points)
                ProjectedPoints.Add(point.point);
            if (!StraightLineGeometry.Project(ProjectedPoints))
            {
                Reset();
                return false;
            }

            for (int index = 0;
                 index < ProjectedPoints.Count;
                 ++index)
            {
                PolylinePoint point =
                    StraightLineGeometry.UseBrushThickness(
                        polyline[index]);
                point.point = ProjectedPoints[index];
                polyline[index] = point;
            }
            if (_processedPolyline == null)
                _processedPolyline = new WeakReference<Polyline>(polyline);
            else
                _processedPolyline.SetTarget(polyline);
            _processedCount = count;
            return true;
        }

        public static void Reset()
        {
            _ownedStroke = null;
            _processedPolyline = null;
            _processedCount = -1;
            ProjectedPoints.Clear();
        }

        private static DrawableLine CurrentLine(
            DrawModule drawModule)
        {
            return drawModule == null
                ? null
                : LineInProgressField?.GetValue(drawModule)
                    as DrawableLine;
        }
    }
}
