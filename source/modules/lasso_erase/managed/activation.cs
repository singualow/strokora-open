namespace Strokora.GameBridge
{
    internal static partial class LassoEraseBridge
    {
        private static bool _restoring;

        public static bool Activate(LineMultiEraser eraser)
        {
            if (_restoring) return false;
            Reset();
            eraser.enabled = true;
            return true;
        }

        public static void RestoreNativeTool()
        {
            Reset();
            var module = DrawModule.DrawModuleInstance;
            if (module == null || module.ActiveDrawTool != DrawModule.DrawTool.MultiEraser) return;
            var hub = DrawingEditCoordinator.ToolHub.GetValue(module) as DrawingToolHub;
            var eraser = hub?.LineMultiEraser;
            if (eraser == null || !eraser.isActiveAndEnabled) return;
            _restoring = true;
            try { eraser.Activate(); }
            finally { _restoring = false; }
        }
    }
}
