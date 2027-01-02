#include "engine/assets/picture.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>

namespace {
    template <class T> using P = Microsoft::WRL::ComPtr<T>;
    constexpr UINT kMostRead = 16384;

    struct Com {
        const bool opened = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        ~Com() { if (opened) CoUninitialize(); }
    };

    void addSmaller(TextureCpu& t) {
        for (int w = t.w, h = t.h; w > 1 || h > 1;) {
            const std::vector<unsigned char>& from = t.mips.back();
            const int nw = std::max(1, w / 2), nh = std::max(1, h / 2);
            std::vector<unsigned char> to(size_t(nw) * size_t(nh) * 4);
            for (int y = 0; y < nh; y++)
                for (int x = 0; x < nw; x++)
                    for (int q = 0; q < 4; q++) {
                        int sum = 2;
                        for (int k = 0; k < 4; k++)
                            sum += from[(size_t(std::min(h - 1, y * 2 + k / 2)) * size_t(w) + size_t(std::min(w - 1, x * 2 + k % 2))) * 4 + size_t(q)];
                        to[(size_t(y) * size_t(nw) + size_t(x)) * 4 + size_t(q)] = static_cast<unsigned char>(sum / 4);
                    }
            t.mips.push_back(std::move(to));
            w = nw;
            h = nh;
        }
    }
}

std::optional<TextureCpu> readPicture(const std::filesystem::path& file, int most) {
    const Com com;
    P<IWICImagingFactory> f;
    P<IWICBitmapDecoder> decoder;
    P<IWICBitmapFrameDecode> frame;
    P<IWICBitmapScaler> scaled;
    P<IWICFormatConverter> converted;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))
        || FAILED(f->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h || w > kMostRead || h > kMostRead)
        return {};
    if (const UINT side = std::max(w, h); side > UINT(most)) w = std::max(1u, w * UINT(most) / side), h = std::max(1u, h * UINT(most) / side);
    constexpr int kBlueFirst = 87;  // DXGI_FORMAT_B8G8R8A8_UNORM
    TextureCpu t{kBlueFirst, 0, int(w), int(h), {}};
    t.mips.emplace_back(size_t(w) * h * 4);
    if (FAILED(f->CreateBitmapScaler(&scaled)) || FAILED(scaled->Initialize(frame.Get(), w, h, WICBitmapInterpolationModeFant))
        || FAILED(f->CreateFormatConverter(&converted))
        || FAILED(converted->Initialize(scaled.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
        || FAILED(converted->CopyPixels(nullptr, w * 4, UINT(t.mips[0].size()), t.mips[0].data())))
        return {};
    addSmaller(t);
    return t;
}
