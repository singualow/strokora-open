#include "interface/composite.h"
#include "imgui_impl_dx11.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace Strokora::Ui::Composite {
namespace {
using Microsoft::WRL::ComPtr;
constexpr char ConShader[] = R"(
Texture2D image : register(t0);
SamplerState linearClamp : register(s0);
cbuffer Parameters : register(b0) {
    float opacity; float scale; float2 origin; float2 offset; float2 extent;
    float opaqueImage; float3 padding;
};
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex vertex(uint id : SV_VertexID) {
    Vertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    float2 position = (origin + (v.uv - origin) * scale) * extent + offset;
    v.position = float4(position * float2(2, -2) + float2(-1, 1), 0, 1);
    return v;
}
float4 pixel(Vertex v) : SV_Target {
    float4 color = image.Sample(linearClamp, v.uv);
    if (opaqueImage > 0) color.a = 1;
    return color * opacity;
}
)";

constexpr char ConAdaptiveInkShader[] = R"(
Texture2D glyphs : register(t0);
Texture2D background : register(t1);
SamplerState glyphSampler : register(s0);
cbuffer InkParameters : register(b1) { float encoded; float3 contrastFill; };
struct Vertex { float4 position : SV_Position; float4 color : COLOR0; float2 uv : TEXCOORD0; };
float3 linearColor(float3 c) {
    return float3(c.r <= 0.04045 ? c.r / 12.92 : pow((c.r + 0.055) / 1.055, 2.4),
        c.g <= 0.04045 ? c.g / 12.92 : pow((c.g + 0.055) / 1.055, 2.4),
        c.b <= 0.04045 ? c.b / 12.92 : pow((c.b + 0.055) / 1.055, 2.4));
}
float3 srgb(float3 c) {
    return float3(c.r <= 0.0031308 ? c.r * 12.92 : 1.055 * pow(c.r, 1.0 / 2.4) - 0.055,
        c.g <= 0.0031308 ? c.g * 12.92 : 1.055 * pow(c.g, 1.0 / 2.4) - 0.055,
        c.b <= 0.0031308 ? c.b * 12.92 : 1.055 * pow(c.b, 1.0 / 2.4) - 0.055);
}
float4 pixel(Vertex v) : SV_Target {
    uint width, height; background.GetDimensions(width, height);
    float3 backdrop = 0;
    [unroll] for (int y = 0; y < 4; ++y) [unroll] for (int x = 0; x < 4; ++x) {
        float3 scene = saturate(background.Load(int3(int2((float2(x, y) + 0.5) * float2(width, height) / 4), 0)).rgb);
        backdrop += encoded > 0.5 ? scene : srgb(scene);
    }
    backdrop /= 16;
    float3 source = contrastFill.x >= 0 ? contrastFill : v.color.rgb;
    float accent = max(source.r, max(source.g, source.b)) - min(source.r, min(source.g, source.b));
    float3 ink = linearColor(lerp(1 - backdrop, source, accent > 0.1 ? 0.85 : 0));
    const float3 weights = float3(0.2126, 0.7152, 0.0722);
    float luminance = dot(linearColor(backdrop), weights), inkLuminance = dot(ink, weights);
    if (luminance > 0.179) {
        float maximum = max(0, (luminance + 0.05) / 4.5 - 0.05);
        ink *= min(1, maximum / max(inkLuminance, 0.00001));
    } else {
        float minimum = min(1, (luminance + 0.05) * 4.5 - 0.05);
        ink = lerp(ink, 1, saturate((minimum - inkLuminance) / max(1 - inkLuminance, 0.00001)));
    }
    if (contrastFill.x >= 0) ink = dot(ink, weights) > 0.179 ? 0 : 1;
    return float4(encoded > 0.5 ? srgb(ink) : ink, glyphs.Sample(glyphSampler, v.uv).a * v.color.a);
}
)";

struct PageSurface {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    D3D11_BOX box{};
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    bool valid = false;
};

struct Resources {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> parameters;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target, previousTarget;
    ComPtr<ID3D11DepthStencilView> previousDepth;
    ComPtr<ID3D11ShaderResourceView> view;
    UINT width = 0, height = 0;
    PageSurface pages[2];
    int currentPage = 0, pageFrame = -1;
    PageSurface inkBackground;
    ComPtr<ID3D11PixelShader> inkPixel;
    ComPtr<ID3D11Buffer> inkParameters, previousInkParameters;
    ComPtr<ID3D11ShaderResourceView> previousInkBackground;
    bool inkActive = false, inkFailed = false, inkEncoded = true;
    bool failed = false, active = false;
} resources;

struct CompositeCommand {
    float opacity;
    float scale;
    ImVec2 origin;
    D3D11_RECT clip;
};

bool initialize(ID3D11Device* device, UINT width, UINT height) {
    resources.device = device; resources.width = width; resources.height = height;
    ComPtr<ID3DBlob> code;
    if (FAILED(D3DCompile(ConShader, std::strlen(ConShader), nullptr, nullptr, nullptr, "vertex", "vs_4_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr)) ||
        FAILED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &resources.vertex))) return false;
    code.Reset();
    if (FAILED(D3DCompile(ConShader, std::strlen(ConShader), nullptr, nullptr, nullptr, "pixel", "ps_4_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr)) ||
        FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &resources.pixel))) return false;
    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0].BlendEnable = TRUE;
    blend.RenderTarget[0].SrcBlend = blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlend = blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOp = blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&blend, &resources.blend))) return false;
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sampler, &resources.sampler))) return false;
    D3D11_BUFFER_DESC constants{};
    constants.ByteWidth = 48; constants.Usage = D3D11_USAGE_DEFAULT;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    return SUCCEEDED(device->CreateBuffer(&constants, nullptr, &resources.parameters));
}

bool prepare() {
    const auto* state = ImGui_ImplDX11_GetRenderState();
    if (!state) return false;
    D3D11_VIEWPORT viewport{}; UINT count = 1;
    state->DeviceContext->RSGetViewports(&count, &viewport);
    const UINT width = static_cast<UINT>(std::ceil(viewport.Width));
    const UINT height = static_cast<UINT>(std::ceil(viewport.Height));
    if (!width || !height || static_cast<std::uint64_t>(width) * height > 33554432) return false;
    if (resources.device.Get() != state->Device || resources.width != width || resources.height != height) {
        reset();
        if (!initialize(state->Device, width, height)) resources.failed = true;
    }
    return !resources.failed;
}

void start(const ImDrawList*, const ImDrawCmd*) {
    if (!prepare()) return;
    const auto* state = ImGui_ImplDX11_GetRenderState();
    if (!resources.target) {
        D3D11_TEXTURE2D_DESC description{};
        description.Width = resources.width; description.Height = resources.height;
        description.MipLevels = description.ArraySize = description.SampleDesc.Count = 1;
        description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(state->Device->CreateTexture2D(&description, nullptr, &resources.texture)) ||
            FAILED(state->Device->CreateRenderTargetView(resources.texture.Get(), nullptr, &resources.target)) ||
            FAILED(state->Device->CreateShaderResourceView(resources.texture.Get(), nullptr, &resources.view))) {
            resources.failed = true;
            return;
        }
    }
    auto* context = state->DeviceContext;
    context->OMGetRenderTargets(1, &resources.previousTarget, &resources.previousDepth);
    const float clear[4] = {};
    context->ClearRenderTargetView(resources.target.Get(), clear);
    ID3D11RenderTargetView* target = resources.target.Get();
    context->OMSetRenderTargets(1, &target, nullptr);
    resources.active = true;
}

void drawImage(const CompositeCommand& data, ID3D11ShaderResourceView* image, ImVec2 offset, ImVec2 extent, bool opaque = false) {
    const auto* state = ImGui_ImplDX11_GetRenderState();
    auto* context = state->DeviceContext;
    const float parameters[12] = {data.opacity, data.scale,
        data.origin.x / resources.width, data.origin.y / resources.height,
        offset.x, offset.y, extent.x, extent.y, opaque ? 1.0f : 0.0f};
    context->UpdateSubresource(resources.parameters.Get(), 0, nullptr, parameters, 0, 0);
    ComPtr<ID3D11Buffer> previousVertexConstants, previousPixelConstants;
    context->VSGetConstantBuffers(0, 1, &previousVertexConstants);
    context->PSGetConstantBuffers(0, 1, &previousPixelConstants);
    ID3D11Buffer* constants = resources.parameters.Get();
    context->VSSetConstantBuffers(0, 1, &constants);
    context->PSSetConstantBuffers(0, 1, &constants);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(resources.vertex.Get(), nullptr, 0);
    context->PSSetShader(resources.pixel.Get(), nullptr, 0);
    ID3D11SamplerState* sampler = resources.sampler.Get();
    context->PSSetSamplers(0, 1, &sampler);
    ID3D11ShaderResourceView* view = image;
    context->PSSetShaderResources(0, 1, &view);
    context->OMSetBlendState(resources.blend.Get(), nullptr, 0xffffffff);
    const D3D11_RECT clip{std::clamp(data.clip.left, 0L, static_cast<LONG>(resources.width)),
        std::clamp(data.clip.top, 0L, static_cast<LONG>(resources.height)),
        std::clamp(data.clip.right, 0L, static_cast<LONG>(resources.width)),
        std::clamp(data.clip.bottom, 0L, static_cast<LONG>(resources.height))};
    context->RSSetScissorRects(1, &clip);
    context->Draw(3, 0);
    view = nullptr; context->PSSetShaderResources(0, 1, &view);
    constants = previousVertexConstants.Get(); context->VSSetConstantBuffers(0, 1, &constants);
    constants = previousPixelConstants.Get(); context->PSSetConstantBuffers(0, 1, &constants);
}

void finish(const ImDrawList*, const ImDrawCmd* command) {
    const auto* state = ImGui_ImplDX11_GetRenderState();
    if (!state || !resources.active) return;
    ID3D11RenderTargetView* target = resources.previousTarget.Get();
    state->DeviceContext->OMSetRenderTargets(1, &target, resources.previousDepth.Get());
    resources.previousTarget.Reset(); resources.previousDepth.Reset(); resources.active = false;
    drawImage(*static_cast<const CompositeCommand*>(command->UserCallbackData), resources.view.Get(), {}, {1, 1});
}

struct PageCommand {
    D3D11_RECT clip;
    float progress;
    int frame;
    bool changed, reset, capture;
};

struct PageTarget {
    ComPtr<ID3D11Texture2D> source;
    D3D11_TEXTURE2D_DESC description{};
    D3D11_BOX box{};
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

bool pageTarget(D3D11_RECT clip, PageTarget& result) {
    const auto* state = ImGui_ImplDX11_GetRenderState();
    auto* context = state->DeviceContext;
    ComPtr<ID3D11RenderTargetView> target;
    context->OMGetRenderTargets(1, &target, nullptr);
    if (!target) return false;
    ComPtr<ID3D11Resource> resource;
    target->GetResource(&resource);
    if (FAILED(resource.As(&result.source))) return false;
    result.source->GetDesc(&result.description);
    const auto& description = result.description;
    D3D11_RENDER_TARGET_VIEW_DESC targetDescription{};
    target->GetDesc(&targetDescription);
    const auto format = result.format = targetDescription.Format;
    if (description.SampleDesc.Count != 1 || description.ArraySize != 1 ||
        (format != DXGI_FORMAT_R8G8B8A8_UNORM && format != DXGI_FORMAT_B8G8R8A8_UNORM &&
         format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB && format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)) return false;
    result.box = {static_cast<UINT>(std::clamp(clip.left, 0L, static_cast<LONG>(description.Width))),
        static_cast<UINT>(std::clamp(clip.top, 0L, static_cast<LONG>(description.Height))), 0,
        static_cast<UINT>(std::clamp(clip.right, 0L, static_cast<LONG>(description.Width))),
        static_cast<UINT>(std::clamp(clip.bottom, 0L, static_cast<LONG>(description.Height))), 1};
    const auto& box = result.box;
    return box.right > box.left && box.bottom > box.top &&
        static_cast<std::uint64_t>(box.right - box.left) * (box.bottom - box.top) <= 8388608;
}

bool copyPage(PageSurface& page, const PageTarget& target, bool required = true) {
    const auto* state = ImGui_ImplDX11_GetRenderState();
    const auto& box = target.box;
    const auto format = target.format;
    const UINT width = box.right - box.left, height = box.bottom - box.top;
    if (!page.texture || page.box.right - page.box.left != width || page.box.bottom - page.box.top != height || page.format != format) {
        page = {};
        auto description = target.description;
        description.Width = width; description.Height = height;
        description.MipLevels = 1; description.Format = format;
        description.Usage = D3D11_USAGE_DEFAULT; description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        description.CPUAccessFlags = description.MiscFlags = 0;
        if (FAILED(state->Device->CreateTexture2D(&description, nullptr, &page.texture)) ||
            FAILED(state->Device->CreateShaderResourceView(page.texture.Get(), nullptr, &page.view))) {
            if (required) resources.failed = true;
            return false;
        }
    }
    state->DeviceContext->CopySubresourceRegion(page.texture.Get(), 0, 0, 0, 0, target.source.Get(), 0, &box);
    page.box = box; page.format = format; page.valid = true;
    return true;
}

void startAdaptiveInk(const ImDrawList*, const ImDrawCmd* command) {
    if (!prepare() || resources.inkFailed) return;
    const auto* state = ImGui_ImplDX11_GetRenderState();
    if (!resources.inkPixel) {
        ComPtr<ID3DBlob> code;
        D3D11_BUFFER_DESC description{};
        description.ByteWidth = 16; description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(D3DCompile(ConAdaptiveInkShader, std::strlen(ConAdaptiveInkShader), nullptr, nullptr, nullptr,
                "pixel", "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr)) ||
            FAILED(state->Device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &resources.inkPixel)) ||
            FAILED(state->Device->CreateBuffer(&description, nullptr, &resources.inkParameters))) {
            resources.inkFailed = true; return;
        }
    }
    PageTarget target;
    if (!pageTarget(*static_cast<const D3D11_RECT*>(command->UserCallbackData), target)) return;
    if (!copyPage(resources.inkBackground, target, false)) { resources.inkFailed = true; return; }
    resources.inkEncoded = target.format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB && target.format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const float parameters[4] = {resources.inkEncoded ? 1.0f : 0.0f, -1, -1, -1};
    auto* context = state->DeviceContext;
    context->UpdateSubresource(resources.inkParameters.Get(), 0, nullptr, parameters, 0, 0);
    context->PSGetConstantBuffers(1, 1, &resources.previousInkParameters);
    context->PSGetShaderResources(1, 1, &resources.previousInkBackground);
    ID3D11Buffer* buffer = resources.inkParameters.Get(); context->PSSetConstantBuffers(1, 1, &buffer);
    ID3D11ShaderResourceView* view = resources.inkBackground.view.Get(); context->PSSetShaderResources(1, 1, &view);
    context->PSSetShader(resources.inkPixel.Get(), nullptr, 0);
    resources.inkActive = true;
}

void contrastInk(const ImDrawList*, const ImDrawCmd* command) {
    if (!resources.inkActive) return;
    const auto& fill = *static_cast<const ImVec4*>(command->UserCallbackData);
    const float parameters[4] = {resources.inkEncoded ? 1.0f : 0.0f, fill.x, fill.y, fill.z};
    ImGui_ImplDX11_GetRenderState()->DeviceContext->UpdateSubresource(
        resources.inkParameters.Get(), 0, nullptr, parameters, 0, 0);
}

void finishAdaptiveInk(const ImDrawList*, const ImDrawCmd*) {
    if (!resources.inkActive) return;
    const auto* state = ImGui_ImplDX11_GetRenderState();
    auto* context = state->DeviceContext;
    ID3D11Buffer* buffer = resources.previousInkParameters.Get(); context->PSSetConstantBuffers(1, 1, &buffer);
    ID3D11ShaderResourceView* view = resources.previousInkBackground.Get(); context->PSSetShaderResources(1, 1, &view);
    resources.previousInkParameters.Reset(); resources.previousInkBackground.Reset(); resources.inkActive = false;
}

void drawPage(const PageSurface& page, float opacity, D3D11_RECT clip) {
    drawImage({opacity, 1, {}, clip}, page.view.Get(),
        {static_cast<float>(page.box.left) / resources.width, static_cast<float>(page.box.top) / resources.height},
        {static_cast<float>(page.box.right - page.box.left) / resources.width,
         static_cast<float>(page.box.bottom - page.box.top) / resources.height}, true);
}

void finishPage(const ImDrawList*, const ImDrawCmd* command) {
    if (!prepare()) return;
    const auto& data = *static_cast<const PageCommand*>(command->UserCallbackData);
    const bool firstSubmission = resources.pageFrame != data.frame;
    resources.pageFrame = data.frame;
    if (firstSubmission && data.reset) for (auto& page : resources.pages) page.valid = false;
    if (!data.capture) return;
    PageTarget target;
    if (!pageTarget(data.clip, target)) return;
    if (firstSubmission && data.changed) resources.currentPage = 1 - resources.currentPage;
    auto& current = resources.pages[resources.currentPage];
    const auto& previous = resources.pages[1 - resources.currentPage];
    if (data.progress < 1 && previous.valid) {
        const float t = data.progress;
        const float blend = t * t * t * (t * (t * 6 - 15) + 10);
        drawPage(previous, 1 - blend, data.clip);
    }
    copyPage(current, target);
}

float* value(ImDrawList& list, ImDrawCmd& command) {
    return command.UserCallbackDataOffset >= 0
        ? reinterpret_cast<float*>(list._CallbacksDataBuf.Data + command.UserCallbackDataOffset)
        : static_cast<float*>(command.UserCallbackData);
}
}

void begin(ImDrawList& list) { list.AddCallback(start); }
void end(ImDrawList& list, float opacity, ImVec2 minimum, ImVec2 maximum, float scale, ImVec2 origin) {
    const ImVec2 viewport = ImGui::GetMainViewport()->Pos;
    const ImVec2 framebuffer = ImGui::GetIO().DisplayFramebufferScale;
    scale = std::clamp(scale, 0.01f, 1.0f);
    const auto transformed = [origin, scale](ImVec2 point) {
        return ImVec2{origin.x + (point.x - origin.x) * scale, origin.y + (point.y - origin.y) * scale};
    };
    minimum = transformed(minimum); maximum = transformed(maximum);
    CompositeCommand data{std::clamp(opacity, 0.0f, 1.0f), scale,
        {(origin.x - viewport.x) * framebuffer.x, (origin.y - viewport.y) * framebuffer.y}, {
        static_cast<LONG>(std::floor((minimum.x - viewport.x - 1) * framebuffer.x)),
        static_cast<LONG>(std::floor((minimum.y - viewport.y - 1) * framebuffer.y)),
        static_cast<LONG>(std::ceil((maximum.x - viewport.x + 1) * framebuffer.x)),
        static_cast<LONG>(std::ceil((maximum.y - viewport.y + 1) * framebuffer.y))}};
    list.AddCallback(finish, &data, sizeof(data));
    list.AddCallback(ImDrawCallback_ResetRenderState);
}
bool multiplyOpacity(ImDrawList& list, float opacity) {
    bool found = false;
    for (auto& command : list.CmdBuffer) if (command.UserCallback == finish) {
        *value(list, command) *= opacity; found = true;
    }
    return found;
}
float opacity(const ImDrawList& list) {
    for (const auto& command : list.CmdBuffer) if (command.UserCallback == finish) {
        const auto* data = command.UserCallbackDataOffset >= 0
            ? list._CallbacksDataBuf.Data + command.UserCallbackDataOffset : static_cast<const ImU8*>(command.UserCallbackData);
        return *reinterpret_cast<const float*>(data);
    }
    return 1.0f;
}
void page(ImDrawList& list, ImVec2 minimum, ImVec2 maximum, float progress,
        bool changed, bool reset, bool capture) {
    const ImVec2 viewport = ImGui::GetMainViewport()->Pos;
    const ImVec2 framebuffer = ImGui::GetIO().DisplayFramebufferScale;
    PageCommand data{{static_cast<LONG>(std::floor((minimum.x - viewport.x) * framebuffer.x)),
        static_cast<LONG>(std::floor((minimum.y - viewport.y) * framebuffer.y)),
        static_cast<LONG>(std::ceil((maximum.x - viewport.x) * framebuffer.x)),
        static_cast<LONG>(std::ceil((maximum.y - viewport.y) * framebuffer.y))},
        std::clamp(progress, 0.0f, 1.0f), ImGui::GetFrameCount(), changed, reset, capture};
    list.AddCallback(finishPage, &data, sizeof(data));
    list.AddCallback(ImDrawCallback_ResetRenderState);
}
void beginAdaptiveInk(ImDrawList& list, ImVec2 minimum, ImVec2 maximum) {
    const ImVec2 origin = ImGui::GetMainViewport()->Pos, scale = ImGui::GetIO().DisplayFramebufferScale;
    D3D11_RECT clip{static_cast<LONG>(std::floor((minimum.x - origin.x) * scale.x)),
        static_cast<LONG>(std::floor((minimum.y - origin.y) * scale.y)),
        static_cast<LONG>(std::ceil((maximum.x - origin.x) * scale.x)),
        static_cast<LONG>(std::ceil((maximum.y - origin.y) * scale.y))};
    list.AddCallback(startAdaptiveInk, &clip, sizeof(clip));
}
void contrastAdaptiveInk(ImDrawList& list, ImVec4 fill) {
    list.AddCallback(contrastInk, &fill, sizeof(fill));
}
void endAdaptiveInk(ImDrawList& list) {
    list.AddCallback(finishAdaptiveInk);
    list.AddCallback(ImDrawCallback_ResetRenderState);
}
void reset() noexcept { resources = Resources{}; }

}
