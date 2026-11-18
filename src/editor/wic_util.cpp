// SPDX-License-Identifier: GPL-3.0-only
#include "editor/wic_util.hpp"

#include <wincodec.h>
#include <wrl/client.h>

#pragma comment(lib, "windowscodecs.lib")

using Microsoft::WRL::ComPtr;

namespace eddi::ui {

bool wic_save_png(const std::wstring& path, const std::vector<uint8_t>& bgra, int w, int h) {
    if (w <= 0 || h <= 0 || bgra.size() != size_t(w) * size_t(h) * 4) return false;
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(f->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    if (FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) || FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    if (FAILED(enc->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(UINT(w), UINT(h)))) return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt)) || FAILED(frame->WritePixels(UINT(h), UINT(w) * 4, UINT(bgra.size()), const_cast<uint8_t*>(bgra.data())))) return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
}

bool wic_load_image(const std::wstring& path, std::vector<uint8_t>& out, int& w, int& h) {
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(dec->GetFrame(0, &frame)) || FAILED(f->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return false;
    UINT uw = 0, uh = 0;
    conv->GetSize(&uw, &uh);
    if (uw == 0 || uh == 0 || uw > 8192 || uh > 8192) return false;
    out.resize(size_t(uw) * uh * 4);
    if (FAILED(conv->CopyPixels(nullptr, uw * 4, UINT(out.size()), out.data()))) return false;
    w = int(uw);
    h = int(uh);
    return true;
}

} // namespace eddi::ui
