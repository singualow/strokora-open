#nullable disable

using System;
using System.Reflection;

namespace Strokora.GameBridge
{
    internal static class ReflectionHelper
    {
        private static readonly BindingFlags InstanceFlags =
            BindingFlags.Instance | BindingFlags.Public |
            BindingFlags.NonPublic;

        internal static FieldInfo FindField(Type type, string name, Type valueType, bool isStatic = false)
        {
            if (valueType == null) return null;
            while (type != null)
            {
                FieldInfo field =
                    type.GetField(name, InstanceFlags | BindingFlags.Static | BindingFlags.DeclaredOnly);
                if (field != null)
                    return field.IsStatic == isStatic && field.FieldType == valueType ? field : null;
                type = type.BaseType;
            }
            return null;
        }

        internal static PropertyInfo FindProperty(Type type, string name, Type valueType, bool isStatic = false)
        {
            if (valueType == null) return null;
            while (type != null)
            {
                PropertyInfo property =
                    type.GetProperty(name, InstanceFlags | BindingFlags.Static | BindingFlags.DeclaredOnly);
                if (property != null) {
                    MethodInfo getter = property.GetGetMethod(true);
                    return getter != null && getter.IsStatic == isStatic && property.PropertyType == valueType &&
                        property.GetIndexParameters().Length == 0 ? property : null;
                }
                type = type.BaseType;
            }
            return null;
        }

        internal static MethodInfo FindMethod(
            Type type,
            string name,
            Type returnType,
            Type[] parameterTypes,
            bool declaredOnly = false)
        {
            return FindMethodCore(type, name, returnType, parameterTypes, false, declaredOnly);
        }

        internal static MethodInfo FindStaticMethod(Type type, string name, Type returnType,
            Type[] parameterTypes)
        {
            return FindMethodCore(type, name, returnType, parameterTypes, true, true);
        }

        private static MethodInfo FindMethodCore(Type type, string name, Type returnType,
            Type[] parameterTypes, bool isStatic, bool declaredOnly)
        {
            if (returnType == null || parameterTypes == null) return null;
            BindingFlags flags = InstanceFlags | BindingFlags.Static | BindingFlags.DeclaredOnly;
            while (type != null)
            {
                MethodInfo result = null;
                foreach (MethodInfo method in type.GetMethods(flags))
                {
                    if (method.Name != name || method.IsStatic != isStatic || method.IsGenericMethod ||
                        (method.CallingConvention & CallingConventions.VarArgs) != 0 ||
                        method.ReturnType != returnType) continue;
                    ParameterInfo[] parameters = method.GetParameters();
                    if (parameters.Length != parameterTypes.Length) continue;
                    bool matches = true;
                    for (int index = 0; index < parameters.Length; ++index)
                        matches &= parameters[index].ParameterType == parameterTypes[index];
                    if (matches)
                    {
                        if (result != null) return null;
                        result = method;
                    }
                }
                if (result != null) return result;
                if (declaredOnly)
                    break;
                type = type.BaseType;
            }
            return null;
        }
    }
}
