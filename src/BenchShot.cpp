#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers
#include "BenchShot.h"
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace rt::bench
{
    namespace
    {
        void WriteJpeg(const std::filesystem::path& file, std::vector<std::uint8_t> pixels, int w, int h, UINT stride)
        {
            using Microsoft::WRL::ComPtr;
            if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
            {
                ComPtr<IWICImagingFactory>    factory;
                ComPtr<IWICStream>            stream;
                ComPtr<IWICBitmapEncoder>     encoder;
                ComPtr<IWICBitmapFrameEncode> frame;
                ComPtr<IPropertyBag2>         props;
                if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
                    SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
                    SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) &&
                    SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
                    SUCCEEDED(encoder->CreateNewFrame(&frame, &props))) {
                    PROPBAG2 option{};
                    wchar_t  name[] = L"ImageQuality";
                    option.pstrName = name;
                    VARIANT value{};
                    value.vt = VT_R4;
                    value.fltVal = 0.95f;  // grain and crawling must stay visible
                    props->Write(1, &option, &value);
                    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
                    if (SUCCEEDED(frame->Initialize(props.Get())) && SUCCEEDED(frame->SetSize(w, h)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
                        SUCCEEDED(frame->WritePixels(h, stride, static_cast<UINT>(pixels.size()), pixels.data())) && SUCCEEDED(frame->Commit())) {
                        encoder->Commit();
                    }
                }
            }
            CoUninitialize();
        }
    }

    bool SaveWindowPicture(const std::filesystem::path& file, int& width, int& height, bool half)
    {
        const HWND window = GetForegroundWindow();
        DWORD      process = 0;
        if (!window || !GetWindowThreadProcessId(window, &process) || process != GetCurrentProcessId()) return false;
        RECT  rc{};
        POINT corner{ 0, 0 };
        if (!GetClientRect(window, &rc) || !ClientToScreen(window, &corner)) return false;
        const int w = rc.right, h = rc.bottom;
        if (w <= 0 || h <= 0) return false;

        const HDC screen = GetDC(nullptr);
        if (!screen) return false;
        const HDC  memory = CreateCompatibleDC(screen);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;  // top row first
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 24;
        info.bmiHeader.biCompression = BI_RGB;
        void*         bits = nullptr;
        const HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const UINT    stride = (static_cast<UINT>(w) * 3 + 3) & ~3u;
        std::vector<std::uint8_t> pixels;
        if (memory && bitmap && bits) {
            const HGDIOBJ before = SelectObject(memory, bitmap);
            if (BitBlt(memory, 0, 0, w, h, screen, corner.x, corner.y, SRCCOPY)) {
                GdiFlush();
                pixels.resize(static_cast<std::size_t>(stride) * h);
                std::memcpy(pixels.data(), bits, pixels.size());
            }
            SelectObject(memory, before);
        }
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        if (pixels.empty()) return false;
        width = w;
        height = h;
        int  outW = w, outH = h;
        UINT outStride = stride;
        if (half && w >= 2 && h >= 2) {  // average each 2x2 block
            outW = w / 2;
            outH = h / 2;
            outStride = (static_cast<UINT>(outW) * 3 + 3) & ~3u;
            std::vector<std::uint8_t> halved(static_cast<std::size_t>(outStride) * outH);
            for (int y = 0; y < outH; ++y) {
                const std::uint8_t* a = pixels.data() + static_cast<std::size_t>(stride) * (y * 2);
                const std::uint8_t* b = a + stride;
                std::uint8_t*       o = halved.data() + static_cast<std::size_t>(outStride) * y;
                for (int x = 0; x < outW * 3; ++x) {
                    const int s = x / 3 * 6 + x % 3;
                    o[x] = static_cast<std::uint8_t>((a[s] + a[s + 3] + b[s] + b[s + 3] + 2) / 4);
                }
            }
            pixels = std::move(halved);
        }
        std::thread(WriteJpeg, file, std::move(pixels), outW, outH, outStride).detach();
        return true;
    }
}
