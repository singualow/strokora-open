#include "interface/backdrop.h"
#include "interface/interface.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdint>

namespace Strokora::Ui::Backdrop {
namespace {
using Microsoft::WRL::ComPtr;

constexpr char ConShader[] = R"(
Texture2D image : register(t0);
SamplerState linearClamp : register(s0);
cbuffer BlurParameters : register(b0) { float2 tapStepUv; float2 padding; };
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex vertex(uint id : SV_VertexID) {
    Vertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return v;
}
float4 downsample(Vertex v) : SV_Target {
    uint w, h; image.GetDimensions(w, h);
    float2 d = 1.5 / float2(w, h);
    float4 result = (image.Sample(linearClamp, v.uv + d) + image.Sample(linearClamp, v.uv - d)
        + image.Sample(linearClamp, v.uv + float2(d.x, -d.y))
        + image.Sample(linearClamp, v.uv + float2(-d.x, d.y))) * 0.25;
    return float4(result.rgb, 1);
}
float4 blur(float2 uv, float2 axis) {
    float2 d = axis * tapStepUv;
    float4 result = image.Sample(linearClamp, uv) * 0.227027
        + (image.Sample(linearClamp, uv + d * 1.384615)
         + image.Sample(linearClamp, uv - d * 1.384615)) * 0.316216
        + (image.Sample(linearClamp, uv + d * 3.230769)
         + image.Sample(linearClamp, uv - d * 3.230769)) * 0.070270;
    return float4(result.rgb, 1);
}
float4 horizontal(Vertex v) : SV_Target { return blur(v.uv, float2(1, 0)); }
float4 vertical(Vertex v) : SV_Target { return blur(v.uv, float2(0, 1)); }
)";

constexpr char ConLuminanceShader[] = R"(
Texture2D image : register(t0);
SamplerState linearClamp : register(s0);
cbuffer Parameters : register(b0) { float4 area; float encoded; float3 padding; };
float average() : SV_Target {
    float sum = 0;
    [loop] for (int y = 0; y < 16; ++y) [loop] for (int x = 0; x < 16; ++x) {
        float2 uv = lerp(area.xy, area.zw, (float2(x, y) + 0.5) / 16);
        float3 c = saturate(image.SampleLevel(linearClamp, uv, 0).rgb);
        if (encoded > 0.5) c = float3(
            c.r <= 0.04045 ? c.r / 12.92 : pow((c.r + 0.055) / 1.055, 2.4),
            c.g <= 0.04045 ? c.g / 12.92 : pow((c.g + 0.055) / 1.055, 2.4),
            c.b <= 0.04045 ? c.b / 12.92 : pow((c.b + 0.055) / 1.055, 2.4));
        sum += dot(c, float3(0.2126, 0.7152, 0.0722));
    }
    return sum / 256;
}
)";

struct LuminanceSlot {
    ComPtr<ID3D11Texture2D> staging;
    ComPtr<ID3D11Query> completed;
    std::uint64_t sequence = 0, generation = 0;
    bool pending = false;
};

struct Adaptation {
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> parameters;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    std::array<LuminanceSlot, 3> slots;
    ImVec4 area{0, 0, 1, 1};
    std::uint64_t sequence = 0, accepted = 0, generation = 0;
    float luminance = 0, strength = 0, darkStrength = 0;
    int frame = -1;
    bool areaValid = false, measured = false, failed = false;
};

struct Resources {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> deferred;
    ComPtr<ID3D11VertexShader> vertex;
    std::array<ComPtr<ID3D11PixelShader>, 3> pixels;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> parameters;
    ComPtr<ID3D11Texture2D> source;
    ComPtr<ID3D11ShaderResourceView> sourceView;
    std::array<ComPtr<ID3D11Texture2D>, 2> textures;
    std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
    D3D11_TEXTURE2D_DESC description{};
    UINT width = 0, height = 0;
    Adaptation adaptation;
    bool ready = false, failed = false;
} resources;

bool initializeAdaptation(ID3D11Device* device) {
    auto& a = resources.adaptation;
    ComPtr<ID3DBlob> code;
    if (FAILED(D3DCompile(ConLuminanceShader, std::strlen(ConLuminanceShader), nullptr, nullptr, nullptr,
            "average", "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr)) ||
        FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &a.pixel))) return false;
    D3D11_BUFFER_DESC constants{};
    constants.ByteWidth = 32; constants.Usage = D3D11_USAGE_DEFAULT;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateBuffer(&constants, nullptr, &a.parameters))) return false;
    D3D11_TEXTURE2D_DESC description{};
    description.Width = description.Height = description.ArraySize = description.MipLevels = description.SampleDesc.Count = 1;
    description.Format = DXGI_FORMAT_R32_FLOAT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &a.texture)) ||
        FAILED(device->CreateRenderTargetView(a.texture.Get(), nullptr, &a.target))) return false;
    description.BindFlags = 0; description.Usage = D3D11_USAGE_STAGING;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    const D3D11_QUERY_DESC query{D3D11_QUERY_EVENT, 0};
    for (auto& slot : a.slots)
        if (FAILED(device->CreateTexture2D(&description, nullptr, &slot.staging)) ||
            FAILED(device->CreateQuery(&query, &slot.completed))) return false;
    return true;
}

void pollLuminance(ID3D11DeviceContext* context) {
    auto& a = resources.adaptation;
    for (auto& slot : a.slots) {
        if (!slot.pending) continue;
        BOOL completed = FALSE;
        const auto status = context->GetData(slot.completed.Get(), &completed, sizeof(completed), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (FAILED(status)) { a.failed = true; a.strength = a.darkStrength = 0; return; }
        if (status != S_OK || !completed) continue;
        D3D11_MAPPED_SUBRESOURCE data{};
        const auto result = context->Map(slot.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &data);
        if (result == DXGI_ERROR_WAS_STILL_DRAWING) continue;
        slot.pending = false;
        if (FAILED(result)) { a.failed = true; a.strength = a.darkStrength = 0; return; }
        const float value = *static_cast<const float*>(data.pData);
        context->Unmap(slot.staging.Get(), 0);
        if (slot.generation == a.generation && slot.sequence > a.accepted && std::isfinite(value)) {
            if (!a.measured || std::abs(value - a.luminance) > 0.015f) a.luminance = std::clamp(value, 0.0f, 1.0f);
            a.accepted = slot.sequence; a.measured = true;
        }
    }
}

bool initialize(ID3D11Device* device, D3D11_TEXTURE2D_DESC description) {
    resources.device = device;
    resources.description = description;
    if (FAILED(device->CreateDeferredContext(0, &resources.deferred))) return false;
    ComPtr<ID3DBlob> code;
    if (FAILED(D3DCompile(ConShader, std::strlen(ConShader), nullptr, nullptr, nullptr,
            "vertex", "vs_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr)) ||
        FAILED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &resources.vertex))) return false;
    const char* entries[] = {"downsample", "horizontal", "vertical"};
    for (std::size_t i = 0; i < resources.pixels.size(); ++i) {
        code.Reset();
        if (FAILED(D3DCompile(ConShader, std::strlen(ConShader), nullptr, nullptr, nullptr,
                entries[i], "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr)) ||
            FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &resources.pixels[i]))) return false;
    }
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sampler, &resources.sampler))) return false;
    const float blurParameters[4] = {
        ConBlurRadiusPixels / (3.230769f * description.Width),
        ConBlurRadiusPixels / (3.230769f * description.Height), 0, 0};
    D3D11_BUFFER_DESC constants{};
    constants.ByteWidth = sizeof(blurParameters);
    constants.Usage = D3D11_USAGE_IMMUTABLE;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    const D3D11_SUBRESOURCE_DATA constantData{blurParameters, 0, 0};
    if (FAILED(device->CreateBuffer(&constants, &constantData, &resources.parameters))) return false;

    description.MipLevels = description.ArraySize = 1;
    description.SampleDesc = {1, 0};
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    description.CPUAccessFlags = description.MiscFlags = 0;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &resources.source)) ||
        FAILED(device->CreateShaderResourceView(resources.source.Get(), nullptr, &resources.sourceView))) return false;

    const UINT divisor = (std::max)(4u, ((std::max)(description.Width, description.Height) + 959u) / 960u);
    resources.width = description.Width = (std::max)(1u, (description.Width + divisor - 1) / divisor);
    resources.height = description.Height = (std::max)(1u, (description.Height + divisor - 1) / divisor);
    description.BindFlags |= D3D11_BIND_RENDER_TARGET;
    for (std::size_t i = 0; i < resources.textures.size(); ++i) {
        if (FAILED(device->CreateTexture2D(&description, nullptr, &resources.textures[i])) ||
            FAILED(device->CreateRenderTargetView(resources.textures[i].Get(), nullptr, &resources.targets[i])) ||
            FAILED(device->CreateShaderResourceView(resources.textures[i].Get(), nullptr, &resources.views[i]))) return false;
    }
    resources.adaptation.failed = !initializeAdaptation(device);
    return true;
}
}

void reset() noexcept { resources = Resources{}; }
void invalidate() noexcept {
    resources.ready = false;
    auto& a = resources.adaptation;
    if (a.areaValid || a.measured) ++a.generation;
    a.areaValid = a.measured = false;
    a.strength = a.darkStrength = 0; a.frame = -1;
}

void capture(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* swapChain) noexcept {
    ComPtr<ID3D11Texture2D> backbuffer;
    if (!swapChain || FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&backbuffer)))) { invalidate(); return; }
    capture(device, context, backbuffer.Get());
}

void capture(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* backbuffer) noexcept {
    resources.ready = false;
    if (!device || !context || !backbuffer) { invalidate(); return; }
    D3D11_TEXTURE2D_DESC description{};
    backbuffer->GetDesc(&description);
    const auto& old = resources.description;
    if (resources.device.Get() != device || old.Width != description.Width || old.Height != description.Height ||
        old.Format != description.Format || old.SampleDesc.Count != description.SampleDesc.Count) {
        reset();
        if (!initialize(device, description)) { resources.failed = true; return; }
    }
    if (resources.failed || !resources.deferred) return;
    pollLuminance(context);
    auto* commands = resources.deferred.Get();
    if (description.SampleDesc.Count > 1)
        commands->ResolveSubresource(resources.source.Get(), 0, backbuffer, 0, description.Format);
    else
        commands->CopyResource(resources.source.Get(), backbuffer);
    const D3D11_VIEWPORT viewport{0, 0, static_cast<float>(resources.width), static_cast<float>(resources.height), 0, 1};
    commands->RSSetViewports(1, &viewport);
    commands->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    commands->VSSetShader(resources.vertex.Get(), nullptr, 0);
    ID3D11SamplerState* sampler = resources.sampler.Get();
    commands->PSSetSamplers(0, 1, &sampler);
    ID3D11Buffer* parameters = resources.parameters.Get();
    commands->PSSetConstantBuffers(0, 1, &parameters);
    for (int pass = 0; pass < 3; ++pass) {
        const int output = pass == 1 ? 1 : 0;
        ID3D11ShaderResourceView* none = nullptr;
        commands->PSSetShaderResources(0, 1, &none);
        ID3D11RenderTargetView* target = resources.targets[output].Get();
        commands->OMSetRenderTargets(1, &target, nullptr);
        ID3D11ShaderResourceView* input = pass == 0 ? resources.sourceView.Get() : resources.views[1 - output].Get();
        commands->PSSetShaderResources(0, 1, &input);
        commands->PSSetShader(resources.pixels[pass].Get(), nullptr, 0);
        commands->Draw(3, 0);
    }
    auto& a = resources.adaptation;
    LuminanceSlot* sampled = nullptr;
    if (a.areaValid && !a.failed) {
        for (auto& slot : a.slots) if (!slot.pending) { sampled = &slot; break; }
    }
    if (sampled) {
        const bool encoded = description.Format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB &&
            description.Format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        const float values[8] = {a.area.x, a.area.y, a.area.z, a.area.w, encoded ? 1.0f : 0.0f};
        commands->UpdateSubresource(a.parameters.Get(), 0, nullptr, values, 0, 0);
        const D3D11_VIEWPORT sampleViewport{0, 0, 1, 1, 0, 1};
        commands->RSSetViewports(1, &sampleViewport);
        ID3D11RenderTargetView* sampleTarget = a.target.Get();
        commands->OMSetRenderTargets(1, &sampleTarget, nullptr);
        ID3D11ShaderResourceView* input = resources.views[0].Get();
        commands->PSSetShaderResources(0, 1, &input);
        ID3D11Buffer* sampleParameters = a.parameters.Get();
        commands->PSSetConstantBuffers(0, 1, &sampleParameters);
        commands->PSSetShader(a.pixel.Get(), nullptr, 0);
        commands->Draw(3, 0);
        commands->OMSetRenderTargets(0, nullptr, nullptr);
        commands->CopyResource(sampled->staging.Get(), a.texture.Get());
        commands->End(sampled->completed.Get());
        sampled->sequence = ++a.sequence; sampled->generation = a.generation;
        sampled->pending = true;
    }
    ComPtr<ID3D11CommandList> list;
    if (FAILED(commands->FinishCommandList(FALSE, &list))) { resources.failed = true; return; }
    context->ExecuteCommandList(list.Get(), TRUE);
    resources.ready = true;
}

ImVec4 materialTint(ImVec2 minimum, ImVec2 maximum) {
    auto& a = resources.adaptation;
    const auto& io = ImGui::GetIO();
    if (!resources.ready || a.failed || io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0) return Theme::palette().glassTint;
    const auto origin = ImGui::GetMainViewport()->Pos;
    const ImVec4 area{std::clamp((minimum.x - origin.x) / io.DisplaySize.x, 0.0f, 1.0f),
        std::clamp((minimum.y - origin.y) / io.DisplaySize.y, 0.0f, 1.0f),
        std::clamp((maximum.x - origin.x) / io.DisplaySize.x, 0.0f, 1.0f),
        std::clamp((maximum.y - origin.y) / io.DisplaySize.y, 0.0f, 1.0f)};
    if (area.z <= area.x || area.w <= area.y) return Theme::palette().glassTint;
    if (!a.areaValid || std::abs(area.x - a.area.x) > 0.0001f || std::abs(area.y - a.area.y) > 0.0001f ||
        std::abs(area.z - a.area.z) > 0.0001f || std::abs(area.w - a.area.w) > 0.0001f) {
        a.area = area; a.areaValid = true; a.measured = false; ++a.generation;
    }
    if (a.frame != ImGui::GetFrameCount()) {
        a.frame = ImGui::GetFrameCount();
        if (a.measured) {
            const float t = std::clamp((a.luminance - 0.30f) / 0.35f, 0.0f, 1.0f);
            const float target = t * t * (3 - 2 * t);
            const float dark = std::clamp((0.12f - a.luminance) / 0.10f, 0.0f, 1.0f);
            const float darkTarget = dark * dark * (3 - 2 * dark);
            const float blend = 1 - std::pow(0.5f, std::max(0.0f, io.DeltaTime) / 0.12f);
            a.strength += (target - a.strength) * blend;
            a.darkStrength += (darkTarget - a.darkStrength) * blend;
        }
    }
    const auto& base = Theme::palette().glassTint;
    const auto& dark = Theme::palette().glassDarkTint;
    const auto& bright = Theme::palette().glassBrightTint;
    return {base.x + (bright.x - base.x) * a.strength + (dark.x - base.x) * a.darkStrength,
        base.y + (bright.y - base.y) * a.strength + (dark.y - base.y) * a.darkStrength,
        base.z + (bright.z - base.z) * a.strength + (dark.z - base.z) * a.darkStrength,
        base.w + (bright.w - base.w) * a.strength + (dark.w - base.w) * a.darkStrength};
}

float materialStrength() {
    return resources.ready && !resources.adaptation.failed ? resources.adaptation.strength : 0;
}

bool draw(ImDrawList& list, ImVec2 minimum, ImVec2 maximum, float radius, float opacity) {
    const auto& io = ImGui::GetIO();
    if (!resources.ready || io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0) return false;
    const auto origin = ImGui::GetMainViewport()->Pos;
    list.AddImageRounded(reinterpret_cast<ImTextureID>(resources.views[0].Get()), minimum, maximum,
        {(minimum.x - origin.x) / io.DisplaySize.x, (minimum.y - origin.y) / io.DisplaySize.y},
        {(maximum.x - origin.x) / io.DisplaySize.x, (maximum.y - origin.y) / io.DisplaySize.y},
        ImGui::GetColorU32(ImVec4{1, 1, 1, opacity}), radius);
    return true;
}

bool drawGlass(ImDrawList& list, ImVec2 minimum, ImVec2 maximum, float radius, float scale) {
    const auto& io = ImGui::GetIO();
    const float width = maximum.x - minimum.x, height = maximum.y - minimum.y;
    if (!resources.ready || io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0 ||
        width <= 0 || height <= 0 || scale <= 0) return false;
    radius = std::clamp(radius, 0.0f, (std::min)(width, height) * 0.5f);
    if (radius < 2) return draw(list, minimum, maximum, radius);
    const auto origin = ImGui::GetMainViewport()->Pos;
    const auto uv = [&](ImVec2 p) {
        return ImVec2{std::clamp((p.x - origin.x) / io.DisplaySize.x, 0.0f, 1.0f),
            std::clamp((p.y - origin.y) / io.DisplaySize.y, 0.0f, 1.0f)};
    };
    const float band = (std::min)(14.0f * scale, radius * 0.75f);
    const auto texture = reinterpret_cast<ImTextureID>(resources.views[0].Get());
    const ImU32 color = ImGui::GetColorU32(ImVec4{1, 1, 1, 1});
    list.PushTexture(texture);
    constexpr int ConSegments = 16, ConCount = (ConSegments + 1) * 4, ConRings = 8;
    list.PrimReserve(ConRings * ConCount * 6 + ConCount * 3, (ConRings + 1) * ConCount + 1);
    const unsigned int first = list._VtxCurrentIdx;
    for (int ring = 0; ring <= ConRings; ++ring) {
        const float depth = ring == 0 ? -1.0f : band * (ring - 1) / (ConRings - 1);
        const float bend = ring == 0 ? 0.0f : std::sin(depth / band * 3.14159265f) * 6.0f * scale;
        const ImVec2 centers[] = {
            {maximum.x - radius, minimum.y + radius}, {maximum.x - radius, maximum.y - radius},
            {minimum.x + radius, maximum.y - radius}, {minimum.x + radius, minimum.y + radius}};
        for (int corner = 0; corner < 4; ++corner) for (int sample = 0; sample <= ConSegments; ++sample) {
            const float angle = (corner - 1 + static_cast<float>(sample) / ConSegments) * 1.57079633f;
            const float x = std::cos(angle), y = std::sin(angle);
            const ImVec2 p{centers[corner].x + x * (radius - depth), centers[corner].y + y * (radius - depth)};
            list.PrimWriteVtx(p, uv({p.x - x * bend, p.y - y * bend}),
                ring == 0 ? color & ~IM_COL32_A_MASK : color);
        }
    }
    const auto centerIndex = static_cast<ImDrawIdx>(first + (ConRings + 1) * ConCount);
    const ImVec2 center{(minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f};
    list.PrimWriteVtx(center, uv(center), color);
    for (int ring = 0; ring < ConRings; ++ring) for (int sample = 0; sample < ConCount; ++sample) {
        const auto a = static_cast<ImDrawIdx>(first + ring * ConCount + sample);
        const auto b = static_cast<ImDrawIdx>(first + ring * ConCount + (sample + 1) % ConCount);
        const auto c = static_cast<ImDrawIdx>(a + ConCount), d = static_cast<ImDrawIdx>(b + ConCount);
        list.PrimWriteIdx(a); list.PrimWriteIdx(b); list.PrimWriteIdx(c);
        list.PrimWriteIdx(c); list.PrimWriteIdx(b); list.PrimWriteIdx(d);
    }
    for (int sample = 0; sample < ConCount; ++sample) {
        list.PrimWriteIdx(static_cast<ImDrawIdx>(first + ConRings * ConCount + sample));
        list.PrimWriteIdx(static_cast<ImDrawIdx>(first + ConRings * ConCount + (sample + 1) % ConCount));
        list.PrimWriteIdx(centerIndex);
    }
    list.PopTexture();
    return true;
}
}
