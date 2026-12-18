using System;
using System.Collections.Generic;
using Shapes;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static class PressurePolygonMesh
    {
        private static readonly List<Vector2> OwnershipTriangle = new List<Vector2> {
            Vector2.zero, Vector2.right, Vector2.up
        };

        internal static void Prepare(Polygon polygon, PressurePolygon contour, bool preview = false)
        {
            if (contour.Vertices == null || contour.Vertices.Length != contour.Points.Count ||
                contour.Triangles == null || contour.Triangles.Length % 3 != 0 ||
                (!preview && contour.Triangles.Length != (contour.Points.Count - 2) * 3))
                throw new InvalidOperationException("Pressure contour has no complete mesh.");
            var original = polygon.points;
            try {
                polygon.points = OwnershipTriangle;
                polygon.UpdateMesh();
            }
            finally { polygon.points = original; }
            polygon.SetPoints(contour.Points);
            var mesh = polygon.Mesh;
            mesh.Clear();
            mesh.SetVertices(contour.Vertices);
            mesh.subMeshCount = 1;
            mesh.SetTriangles(contour.Triangles, 0);
            polygon.meshOutOfDate = false;
            polygon.UpdateMesh();
        }
    }
}
