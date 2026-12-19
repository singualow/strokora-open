using UnityEngine;
using UnityEngine.UI;
using Object=UnityEngine.Object;

namespace Strokora.GameBridge
{

    internal sealed class ToolOption
    {
        private static readonly Color Amber=new Color32(218,115,13,255);
        private static readonly Color Cream=new Color32(255,240,218,255);
        internal static readonly Color Grey=new Color32(148,150,163,255);
        internal readonly Image Edge;
        private readonly Image _paper,_icon;
        private bool? _selected;

        internal ToolOption(Image edge,Image paper,Image icon=null)
        {
            Edge=edge;
            _paper=paper;
            _icon=icon;
        }

        internal void Highlight(bool selected)
        {
            if (_selected==selected) return;
            _selected=selected;
            Edge.color=selected ? Amber : Grey;
            _paper.rectTransform.sizeDelta=Edge.rectTransform.sizeDelta-Vector2.one*(selected ? 6 : 4);
            if (_icon==null) return;
            _paper.color=selected ? Cream : Color.white;
            _icon.color=selected ? Amber : Color.black;
        }
    }

    internal sealed class PolygonGlyphs : System.IDisposable
    {
        internal enum Glyph { Paper, Layer, Stack, Copy, Delete }
        private const int Size=160;
        private readonly Sprite[] _sprites=new Sprite[(int)Glyph.Delete+1];

        internal Sprite this[Glyph kind]
        {
            get {
                int i=(int)kind;
                if (_sprites[i]!=null) return _sprites[i];
                var pixels=new Color32[Size*Size];
                for (int y=0;y<Size;y++) for (int x=0;x<Size;x++)
                    pixels[y*Size+x]=Pixel(kind,(x+.5f)*.5f-40,(y+.5f)*.5f-40);
                var texture=new Texture2D(Size,Size,TextureFormat.RGBA32,false) {
                    hideFlags=HideFlags.DontSave,wrapMode=TextureWrapMode.Clamp,filterMode=FilterMode.Bilinear
                };
                texture.SetPixels32(pixels);
                texture.Apply(false,true);
                var sprite=Sprite.Create(texture,new Rect(0,0,Size,Size),new Vector2(.5f,.5f),100,0,SpriteMeshType.FullRect);
                sprite.hideFlags=HideFlags.DontSave;
                return _sprites[i]=sprite;
            }
        }

        public void Dispose()
        {
            foreach (var sprite in _sprites) if (sprite!=null) {
                Object.Destroy(sprite.texture);
                Object.Destroy(sprite);
            }
        }

        private static float Box(float x,float y,float w,float h,float radius)
        {
            float dx=Mathf.Abs(x)-w+radius,dy=Mathf.Abs(y)-h+radius;
            if (dx<=0 || dy<=0) return radius-Mathf.Max(dx,dy);
            return radius-Mathf.Sqrt(dx*dx+dy*dy);
        }
        private static float Cover(float d) => Mathf.Clamp01(.5f+d*.8f);
        internal static Color Pixel(Glyph kind,float x,float y)
        {
            float u=Mathf.Abs(x);
            if (kind==Glyph.Paper)
                return new Color(1,1,1,Cover(Box(x,y,39.5f,39.5f,16.5f)));
            float ink;
            if (kind==Glyph.Layer || kind==Glyph.Stack) {
                float top=kind==Glyph.Stack ? 12 : 0;
                ink=17-u*.54f-Mathf.Abs(y-top);
                if (kind==Glyph.Stack) {
                    float ridge=y+17-u*.54f;
                    ink=Mathf.Max(ink,Mathf.Min(31-u,3.5f-Mathf.Abs(ridge)));
                    ink=Mathf.Max(ink,Mathf.Min(31-u,3.5f-Mathf.Abs(ridge+12)));
                }
                return new Color(1,1,1,Cover(ink));
            } else if (kind==Glyph.Copy) {
                float front=Box(x-7,y+7,18,21,5);
                float back=Box(x+7,y-7,18,21,5);
                ink=Mathf.Max(Mathf.Min(Mathf.Min(back,6-back),-front-4),Mathf.Min(front,6-front));
            } else {
                float body=Box(x,y+7,20,21,4);
                body=Mathf.Min(body,-Box(u-6,y+7,2.5f,13,2));
                ink=Mathf.Max(body,Box(x,y-21,25,3.5f,2));
                ink=Mathf.Max(ink,Box(x,y-26,10,4,3));
            }
            return new Color(0,0,0,Cover(ink));
        }
    }
}
