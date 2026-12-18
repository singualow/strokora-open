using System;
using System.Collections.Generic;
using System.Diagnostics;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal sealed partial class PressurePreview
    {
        private const int ConPreviewGrains=192;
        private SprayField _spray;
        private int _seen;
        private long _lastSpray;
        private Vector2? _origin;
        private PressurePolygon _batch;
        private int _displayed;

        internal void BeginSpray(Vector2? origin,ChainEdges edges)
        {
            _origin=origin;
            _lastSpray=Stopwatch.GetTimestamp();
            _spray=new SprayField(_source.Thickness*.5f,Style,unchecked((uint)_lastSpray),edges);
        }

        private void RenderSpray()
        {
            long now=Stopwatch.GetTimestamp();
            float elapsed=Math.Min(.1f,(float)(now-_lastSpray)/Stopwatch.Frequency);
            _lastSpray=now;
            int before=_spray.Grains.Count;
            if (_origin.HasValue && before==0) _spray.Add(_origin.Value,0,1);
            if (_raw.Count==0) {
                if (_origin.HasValue) _spray.Add(_origin.Value,elapsed,1);
            } else {
                int samples=Math.Max(1,_raw.Count-_seen);
                for (int i=_raw.Count-samples;i<_raw.Count;i++) {
                    var p=_raw[i];
                    _spray.Add(p.Point,elapsed/samples,Mathf.Clamp01(p.HalfWidth*2f/_source.Thickness));
                }
                _seen=_raw.Count;
            }
            int count=_spray.Grains.Count;
            if (_displayed==count) return;
            for (int chunk=_displayed/ConPreviewGrains;chunk*ConPreviewGrains<count;chunk++) {
                int start=chunk*ConPreviewGrains;
                int length=Math.Min(ConPreviewGrains,count-start);
                if (chunk==_visuals.Count) _visuals.Add(new List<Shapes.Polygon>());
                var visuals=_visuals[chunk];
                int used=0;
                void Show(PressurePolygon piece) {
                    if (used==visuals.Count) visuals.Add(CreateVisual());
                    var visual=visuals[used++];
                    PressurePolygonMesh.Prepare(visual,piece,true);
                    visual.enabled=true;
                }
                Show(PreviewGrains(start,length));
                for (int i=used;i<visuals.Count;i++) visuals[i].enabled=false;
            }
            _displayed=count;
        }

        private PressurePolygon PreviewGrains(int start,int count)
        {
            _batch ??= new PressurePolygon {
                Points=new List<Vector2>(4*ConPreviewGrains),
                Vertices=new Vector3[4*ConPreviewGrains],
                Triangles=new int[6*ConPreviewGrains]
            };
            _batch.Points.Clear();
            for (int i=0;i<count;i++) {
                var g=_spray.Grains[start+i];
                _batch.Points.Add(g.Point-Vector2.right*g.Radius);
                _batch.Points.Add(g.Point+Vector2.up*g.Radius);
                _batch.Points.Add(g.Point+Vector2.right*g.Radius);
                _batch.Points.Add(g.Point-Vector2.up*g.Radius);
                int j=i*6, k=i*4;
                var t=_batch.Triangles;
                t[j]=k; t[j+1]=k+1; t[j+2]=k+2;
                t[j+3]=k; t[j+4]=k+2; t[j+5]=k+3;
            }

            Array.Clear(_batch.Triangles,count*6,(ConPreviewGrains-count)*6);
            while (_batch.Points.Count<_batch.Vertices.Length) _batch.Points.Add(_batch.Points[0]);
            for (int i=0;i<_batch.Points.Count;i++) _batch.Vertices[i]=_batch.Points[i];
            return _batch;
        }
    }
}
