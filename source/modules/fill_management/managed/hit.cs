using UnityEngine;

namespace Strokora.GameBridge
{
    internal enum VirtualBucketHit { Native, Region, Recolor, Ignore }

    internal static partial class FillBridge
    {
        internal delegate VirtualBucketHit BucketHitTest(DrawModule module, Vector2 point, out SelectiveFillableLine target);
        internal static BucketHitTest VirtualHitTest;

        internal static VirtualBucketHit ResolveBucketHit(DrawModule module, Vector2 point, out SelectiveFillableLine target)
        {
            target = null;
            return VirtualHitTest == null ? VirtualBucketHit.Native : VirtualHitTest(module, point, out target);
        }
    }
}
