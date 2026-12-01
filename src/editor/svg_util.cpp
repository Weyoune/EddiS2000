// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/svg_util.hpp"

#include <windows.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dxgi.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>

#include "editor/wic_util.hpp"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "shlwapi.lib")

using Microsoft::WRL::ComPtr;

namespace eddi::ui {

namespace {

bool fail(std::string* why, const char* m) {
    if (why) *why = m;
    return false;
}

} // namespace

bool svg_render(const std::wstring& path, int max_side, bm98::Rgba& out, std::string* why) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    struct Uninit { HRESULT h; ~Uninit() { if (SUCCEEDED(h)) CoUninitialize(); } } uninit{co};
    ComPtr<ID3D11Device> d3d;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    if (FAILED(hr)) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    if (FAILED(hr)) return fail(why, "Direct3D ist nicht verfügbar");
    ComPtr<IDXGIDevice> dxgi;
    if (FAILED(d3d.As(&dxgi))) return fail(why, "DXGI ist nicht verfügbar");
    ComPtr<ID2D1Factory1> factory;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&factory)))) return fail(why, "Direct2D ist nicht verfügbar");
    ComPtr<ID2D1Device> dev;
    if (FAILED(factory->CreateDevice(dxgi.Get(), &dev))) return fail(why, "Direct2D-Gerät konnte nicht erzeugt werden");
    ComPtr<ID2D1DeviceContext> dc;
    if (FAILED(dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) return fail(why, "Direct2D-Kontext konnte nicht erzeugt werden");
    ComPtr<ID2D1DeviceContext5> dc5;
    if (FAILED(dc.As(&dc5))) return fail(why, "Diese Windows-Version kann keine SVG-Dateien zeichnen (ab Windows 10 1703)");
    ComPtr<IStream> stream;
    if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &stream))) return fail(why, "Die Datei lässt sich nicht öffnen");
    ComPtr<ID2D1SvgDocument> doc;
    if (FAILED(dc5->CreateSvgDocument(stream.Get(), D2D1::SizeF(1000, 1000), &doc))) return fail(why, "Die SVG-Datei lässt sich nicht lesen");
    // size of the picture: width / height of the root, else its viewBox
    float sw = 0, sh = 0;
    ComPtr<ID2D1SvgElement> root;
    doc->GetRoot(&root);
    if (root) {
        root->GetAttributeValue(L"width", D2D1_SVG_ATTRIBUTE_POD_TYPE_FLOAT, &sw, sizeof sw);
        root->GetAttributeValue(L"height", D2D1_SVG_ATTRIBUTE_POD_TYPE_FLOAT, &sh, sizeof sh);
        D2D1_SVG_VIEWBOX vb{};
        if ((sw <= 0 || sh <= 0) && SUCCEEDED(root->GetAttributeValue(L"viewBox", D2D1_SVG_ATTRIBUTE_POD_TYPE_VIEWBOX, &vb, sizeof vb))) sw = vb.width, sh = vb.height;
    }
    if (sw <= 0 || sh <= 0) sw = sh = 512;
    const float sc = float(max_side) / std::max(sw, sh);
    const int W = std::max(1, int(sw * sc + 0.5f)), H = std::max(1, int(sh * sc + 0.5f));
    D2D1_BITMAP_PROPERTIES1 tp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1Bitmap1> target, staging;
    if (FAILED(dc->CreateBitmap(D2D1::SizeU(UINT32(W), UINT32(H)), nullptr, 0, tp, &target))) return fail(why, "Bild zu groß");
    dc->SetTarget(target.Get());
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    dc->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc));
    dc5->DrawSvgDocument(doc.Get());
    if (FAILED(dc->EndDraw())) return fail(why, "Zeichnen fehlgeschlagen");
    D2D1_BITMAP_PROPERTIES1 sp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(dc->CreateBitmap(D2D1::SizeU(UINT32(W), UINT32(H)), nullptr, 0, sp, &staging))) return fail(why, "Lesepuffer fehlt");
    if (FAILED(staging->CopyFromBitmap(nullptr, target.Get(), nullptr))) return fail(why, "Kopieren fehlgeschlagen");
    D2D1_MAPPED_RECT m{};
    if (FAILED(staging->Map(D2D1_MAP_OPTIONS_READ, &m))) return fail(why, "Lesen fehlgeschlagen");
    out = bm98::Rgba(W, H);
    for (int y = 0; y < H; ++y) {
        const uint8_t* s = m.bits + size_t(y) * m.pitch;
        for (int x = 0; x < W; ++x) {
            const uint8_t a = s[x * 4 + 3];
            uint8_t* d = out.at(x, y);
            for (int c = 0; c < 3; ++c) d[c] = a ? uint8_t(std::min(255, (s[x * 4 + c] * 255 + a / 2) / a)) : 0;  // premultiplied -> straight
            d[3] = a;
        }
    }
    staging->Unmap();
    return true;
}

bool load_logo_file(const std::wstring& path, bm98::Rgba& out, std::string* why) {
    std::wstring ext = path.substr(path.find_last_of(L'.') == std::wstring::npos ? path.size() : path.find_last_of(L'.'));
    std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    if (ext == L".svg") return svg_render(path, 1024, out, why);
    std::vector<uint8_t> bgra;
    int w = 0, h = 0;
    if (!wic_load_image(path, bgra, w, h)) return fail(why, "Das Bild lässt sich nicht lesen");
    out = bm98::Rgba(w, h);
    out.px = std::move(bgra);
    return true;
}

} // namespace eddi::ui
