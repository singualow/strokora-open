using Clipper2Lib;
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.UI;

namespace Strokora.GameBridge
{

    internal sealed class MarqueeGraphic : MaskableGraphic
    {
        private const float Pitch=10, InkLength=5.5f;
        private bool _active;
        private List<Vector2> _trace;
        internal void Trace(List<Vector2> points)
        {
            if (points==null && _trace==null) return;
            _trace=points;
            SetVerticesDirty();
        }
        private VertexHelper _mesh;
        private static readonly Color Ink=new Color32(31,37,49,255);
        private static readonly Color Accent=new Color32(25,110,215,255);
        internal void Highlight(bool active)
        {
            if (_active==active) return;
            _active=active;
            SetVerticesDirty();
        }
        private void Line(Vector2 a,Vector2 b,float width,Color tint)
        {
            int i=_mesh.currentVertCount;
            var n=Vector2.Perpendicular(b-a).normalized*(width*.5f);
            _mesh.AddVert(a+n,tint,Vector2.zero);
            _mesh.AddVert(b+n,tint,Vector2.zero);
            _mesh.AddVert(b-n,tint,Vector2.zero);
            _mesh.AddVert(a-n,tint,Vector2.zero);
            _mesh.AddTriangle(i,i+1,i+2);
            _mesh.AddTriangle(i,i+2,i+3);
        }
        private void Dot(Vector2 center,float radius,Color tint)
        {
            int i=_mesh.currentVertCount;
            _mesh.AddVert(center,tint,Vector2.zero);
            for (int j=0;j<=32;j++) {
                float a=j*Mathf.PI/16;
                _mesh.AddVert(center+new Vector2(Mathf.Cos(a),Mathf.Sin(a))*radius,tint,Vector2.zero);
                if (j>0) _mesh.AddTriangle(i,i+j+1,i+j);
            }
        }
        private void Box(float x,float y,float w,float h,Color tint) =>
            Line(new Vector2(x-w*.5f,y),new Vector2(x+w*.5f,y),h,tint);
        private void Mark(Vector2 a,Vector2 b,Color tint)
        {
            Line(a,b,3,Color.white);
            Line(a,b,1.6f,tint);
        }

        private void Dash(Vector2 a,Vector2 b,Color tint)
        {
            int count=Mathf.Clamp(Mathf.RoundToInt((a-b).magnitude/Pitch),1,512);
            float fraction=InkLength/Pitch;
            for (int i=0;i<count;i++)
                Mark(Vector2.Lerp(a,b,i/(float)count),Vector2.Lerp(a,b,(i+fraction)/count),tint);
        }

        private void TraceOutline(Vector2 center)
        {
            float length=0;
            for (int i=1;i<_trace.Count;i++) length+=Vector2.Distance(_trace[i-1],_trace[i]);

            float pitch=Mathf.Max(Pitch,length/4096);
            float ink=pitch*(InkLength/Pitch);
            double offset=0;
            for (int i=1;i<_trace.Count;i++) {
                var a=_trace[i-1]-center;
                var b=_trace[i]-center;
                float span=Vector2.Distance(a,b);
                if (span<=0) continue;
                for (double start=-offset;start<span;start+=pitch) {
                    if (start+ink<=0) continue;
                    Mark(Vector2.Lerp(a,b,(float)(start/span)),Vector2.Lerp(a,b,(float)((start+ink)/span)),Ink);
                }
                offset=(offset+span)%pitch;
            }
            if (_trace.Count>=3 && _trace[_trace.Count-1]!=_trace[0]) Dash(_trace[_trace.Count-1]-center,_trace[0]-center,Accent);
        }

        protected override void OnPopulateMesh(VertexHelper mesh)
        {
            mesh.Clear();
            _mesh=mesh;
            if (_trace!=null) {
                TraceOutline(rectTransform.anchoredPosition);
                return;
            }
            var h=rectTransform.rect.size*.5f;
            var p=new Vector2(-h.x,h.y);
            Dash(p,h,Ink);
            Dash(h,-p,Ink);
            Dash(-p,-h,Ink);
            Dash(-h,p,Ink);
            if (!_active) return;
            Box(0,h.y+14,3,28,Color.white);
            Box(0,h.y+14,1.5f,28,Accent);
            var knob=new Vector2(0,h.y+28);
            Dot(knob,7,Color.white);
            Dot(knob,5,Accent);
            for (int j=0;j<4;j++) {
                float x=(j&1)==0 ? -h.x : h.x,y=j<2 ? -h.y : h.y;
                Box(x,y,10,10,Accent);
                Box(x,y,7,7,Color.white);
            }
        }
    }
}
