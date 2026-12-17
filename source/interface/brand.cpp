#include "interface/brand.h"
#include "interface/interface.h"
#include "resources/resources.h"

#include "imgui_internal.h"
#include "backends/imgui_impl_dx11.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Strokora::Ui::Brand {
namespace {
using Microsoft::WRL::ComPtr;
constexpr int ConSourceSize = 256;
constexpr int ConMaximumDisplaySize = 128;
constexpr std::size_t ConMaximumCachedSizes = 8;
constexpr UINT ConMaximumImageSide = 1024;
std::unique_ptr<ImTextureData> sourceTexture;
std::array<std::unique_ptr<ImTextureData>, ConMaximumCachedSizes> sizedTextures;
std::array<bool, ConMaximumDisplaySize + 1> sizeAttempted{};
bool attempted = false;
std::unique_ptr<ImTextureData> brushTexture;
bool brushAttempted = false;

struct ImagingFactory {
    HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> factory;
    ImagingFactory() {
        if (SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE)
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    }
    ~ImagingFactory() { factory.Reset(); if (SUCCEEDED(apartment)) CoUninitialize(); }
};

template<typename Pixels>
bool decodeImage(std::string_view bytes, UINT expectedSquareSize, UINT maximumSide, Pixels targetPixels) {
    if (bytes.empty()) return false;
    if (!expectedSquareSize && bytes.substr(0, 8) != "\x89PNG\r\n\x1a\n") return false;
    ImagingFactory imaging;
    if (!imaging.factory) return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> rgba;
    UINT width = 0, height = 0;
    const bool decoded = SUCCEEDED(imaging.factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data())),
            static_cast<DWORD>(bytes.size()))) &&
        SUCCEEDED(imaging.factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&width, &height)) &&
        width > 0 && height > 0 && width <= ConMaximumImageSide && height <= ConMaximumImageSide &&
        (!expectedSquareSize || (width == expectedSquareSize && height == expectedSquareSize));
    if (!decoded) return false;
    GUID format;
    if (!expectedSquareSize && (FAILED(decoder->GetContainerFormat(&format)) || format != GUID_ContainerFormatPng)) return false;
    IWICBitmapSource* source = frame.Get();
    ComPtr<IWICBitmapScaler> scaler;
    const UINT longest = std::max(width, height);
    if (longest > maximumSide) {
        width = std::max(1u, width * maximumSide / longest);
        height = std::max(1u, height * maximumSide / longest);
        if (FAILED(imaging.factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source, width, height, WICBitmapInterpolationModeFant))) return false;
        source = scaler.Get();
    }
    if (FAILED(imaging.factory->CreateFormatConverter(&rgba)) ||
        FAILED(rgba->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    return SUCCEEDED(rgba->CopyPixels(nullptr, width * 4, width * height * 4, targetPixels(width, height)));
}

std::unique_ptr<ImTextureData> readTexture(std::string_view bytes, UINT expectedSquareSize, UINT maximumSide = ConMaximumImageSide) {
    std::unique_ptr<ImTextureData> texture;
    if (!decodeImage(bytes, expectedSquareSize, maximumSide, [&](UINT width, UINT height) {
        texture = std::make_unique<ImTextureData>();
        texture->Create(ImTextureFormat_RGBA32, static_cast<int>(width), static_cast<int>(height));
        texture->UseColors = true;
        return texture->Pixels;
    })) return {};
    return texture;
}

std::unique_ptr<ImTextureData> readIcon() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&readIcon), &module)) return {};
    const auto group = FindResourceW(module, MAKEINTRESOURCEW(STROKORA_RESOURCE_LAUNCHER_ICON), RT_GROUP_ICON);
    const auto groupData = group ? LoadResource(module, group) : nullptr;
    const auto* directory = groupData ? static_cast<const unsigned char*>(LockResource(groupData)) : nullptr;
    if (!directory) return {};
    const int imageId = LookupIconIdFromDirectoryEx(const_cast<PBYTE>(directory), TRUE,
        ConSourceSize, ConSourceSize, LR_DEFAULTCOLOR);
    const auto image = imageId ? FindResourceW(module, MAKEINTRESOURCEW(imageId), RT_ICON) : nullptr;
    const auto data = image ? LoadResource(module, image) : nullptr;
    const auto* bytes = data ? static_cast<const char*>(LockResource(data)) : nullptr;
    return bytes ? readTexture({bytes, SizeofResource(module, image)}, ConSourceSize) : nullptr;
}

std::unique_ptr<ImTextureData> makeTexture(int size) {
    auto result = std::make_unique<ImTextureData>();
    result->Create(ImTextureFormat_RGBA32, size, size);
    ImagingFactory imaging;
    if (!imaging.factory) return {};
    ComPtr<IWICBitmap> source;
    ComPtr<IWICFormatConverter> premultiplied, rgba;
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(imaging.factory->CreateBitmapFromMemory(ConSourceSize, ConSourceSize,
            GUID_WICPixelFormat32bppRGBA, sourceTexture->GetPitch(), sourceTexture->GetSizeInBytes(),
            sourceTexture->Pixels, &source)) ||
        FAILED(imaging.factory->CreateFormatConverter(&premultiplied)) ||
        FAILED(premultiplied->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(imaging.factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(premultiplied.Get(), size, size, WICBitmapInterpolationModeFant)) ||
        FAILED(imaging.factory->CreateFormatConverter(&rgba)) ||
        FAILED(rgba->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(rgba->CopyPixels(nullptr, size * 4, size * size * 4, result->Pixels))) return {};
    result->UseColors = true;
    ImGui::RegisterUserTexture(result.get());
    return result;
}

void destroyTexture(std::unique_ptr<ImTextureData>& value) {
    if (!value) return;
    value->WantDestroyNextFrame = true;
    value->UnusedFrames = 1;
    value->SetStatus(ImTextureStatus_WantDestroy);
    ImGui_ImplDX11_UpdateTexture(value.get());
    ImGui::UnregisterUserTexture(value.get());
    value.reset();
}
}

bool initialize() {
    if (attempted) return sourceTexture != nullptr;
    attempted = true;
    sourceTexture = readIcon();
    if (!sourceTexture) return false;
    ImGui::RegisterUserTexture(sourceTexture.get());
    return true;
}

void draw(ImDrawList& list, ImVec2 center, float size) {
    if (!sourceTexture || !std::isfinite(size) || size <= 0) return;
    const int pixels = std::max(1, static_cast<int>(std::round(std::min(size, static_cast<float>(ConMaximumDisplaySize)))));
    ImTextureData* selected = sourceTexture.get();
    std::unique_ptr<ImTextureData>* empty = nullptr;
    for (auto& cached : sizedTextures) {
        if (!cached) { if (!empty) empty = &cached; continue; }
        if (cached->Width == pixels) { selected = cached.get(); break; }
    }
    if (selected == sourceTexture.get() && empty && size <= ConMaximumDisplaySize && !sizeAttempted[pixels]) {
        sizeAttempted[pixels] = true;
        *empty = makeTexture(pixels);
        if (*empty) selected = empty->get();
    }
    const float displaySize = size <= ConMaximumDisplaySize ? static_cast<float>(pixels) : std::round(size);
    const ImVec2 minimum{std::round(center.x - displaySize * 0.5f), std::round(center.y - displaySize * 0.5f)};
    list.AddImage(selected->GetTexRef(), minimum, {minimum.x + displaySize, minimum.y + displaySize},
        {0, 0}, {1, 1}, ImGui::GetColorU32(ImVec4{1, 1, 1, 1}));
}

bool drawBrush(ImDrawList& list, int index, ImVec2 center, float size) {
    constexpr int ConAtlasWidth = 384, ConAtlasHeight = 640;

    constexpr float ConCenters[][2] = {{67,68.5f},{67.5f,69},{63,68},{70,65},{65,64},
        {61.5f,64.5f},{63.5f,64},{59.5f,66},{61,63.5f},{64,64},{64,64},{64,64},{64,64}};
    if (index < 0 || index >= static_cast<int>(std::size(ConCenters)) || size < 1) return false;
    if (!brushAttempted) {
        brushAttempted = true;
        HMODULE module = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&drawBrush), &module)) {
            const auto image = FindResourceW(module, MAKEINTRESOURCEW(STROKORA_RESOURCE_BRUSHES), RT_RCDATA);
            const auto data = image ? LoadResource(module, image) : nullptr;
            const auto* bytes = data ? static_cast<const char*>(LockResource(data)) : nullptr;
            if (bytes) brushTexture = readTexture({bytes, SizeofResource(module, image)}, 0);
            if (brushTexture && (brushTexture->Width != ConAtlasWidth || brushTexture->Height != ConAtlasHeight))
                brushTexture.reset();
            if (brushTexture) ImGui::RegisterUserTexture(brushTexture.get());
        }
    }
    if (!brushTexture) return false;
    const float x = 128 * (index % 3) + ConCenters[index][0];
    const float y = 128 * (index / 3) + ConCenters[index][1];
    const ImVec2 p{std::round(center.x - size * .5f), std::round(center.y - size * .5f)};
    list.AddImage(brushTexture->GetTexRef(), p, {p.x + size, p.y + size},
        {(x - 55.5f) / ConAtlasWidth, (y - 55.5f) / ConAtlasHeight},
        {(x + 55.5f) / ConAtlasWidth, (y + 55.5f) / ConAtlasHeight});
    return true;
}

void shutdown() {
    destroyTexture(brushTexture);
    brushAttempted = false;
    for (auto& cached : sizedTextures) destroyTexture(cached);
    destroyTexture(sourceTexture);
    sizeAttempted = {};
    attempted = false;
}
}
