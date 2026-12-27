#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers
#include "BenchShot.h"
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdint>
#include <algorithm>
#include <cstring>
#include <mutex>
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

        std::mutex   g_noticeLock;
        std::wstring g_notice;
        bool         g_noticePictures = false;
        std::wstring g_results;  // 0.72.0

        HFONT ResultsFont(int size)
        {
            return CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
        }

        LRESULT CALLBACK NoticeProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
        {
            static bool excluded = false;
            static bool panel = false;  // 0.72.0: showing the results, not the banner
            static std::wstring shown;
            static int fontSize = 14;
            if (msg == WM_CREATE) {
                excluded = SetWindowDisplayAffinity(wnd, 0x11 /* WDA_EXCLUDEFROMCAPTURE */) != FALSE;
                return 0;
            }
            if (msg == WM_TIMER) {
                std::wstring text;
                bool         pictures = false, results = false;
                {
                    std::lock_guard lock(g_noticeLock);
                    results = g_notice.empty() && !g_results.empty();
                    text = results ? g_results : g_notice;
                    pictures = g_noticePictures;
                }
                if (results != panel) {  // the banner stays out of captures, the results do not
                    panel = results;
                    excluded = SetWindowDisplayAffinity(wnd, results ? 0 /* WDA_NONE */ : 0x11) != FALSE && !results;
                    shown.clear();
                }
                const HWND game = GetForegroundWindow();
                DWORD      process = 0;
                RECT       rc{};
                POINT      corner{ 0, 0 };
                const bool show = !text.empty() && (results || excluded || !pictures) && game && GetWindowThreadProcessId(game, &process) &&
                                  process == GetCurrentProcessId() && GetClientRect(game, &rc) && ClientToScreen(game, &corner);
                if (!show) {
                    if (IsWindowVisible(wnd)) ShowWindow(wnd, SW_HIDE);
                    return 0;
                }
                int w = rc.right * 3 / 5, h = rc.bottom / 12, top = rc.bottom / 40;
                if (results) {  // 0.73.0: small text (owner: fit small displays), the window just big enough for it
                    fontSize = (std::max)(11, static_cast<int>(rc.bottom) / 72);
                    const HDC   dc = GetDC(wnd);
                    const HFONT font = ResultsFont(fontSize);
                    const HGDIOBJ before = SelectObject(dc, font);
                    RECT box{};
                    DrawTextW(dc, text.c_str(), -1, &box, DT_CALCRECT | DT_NOPREFIX);
                    SelectObject(dc, before);
                    DeleteObject(font);
                    ReleaseDC(wnd, dc);
                    w = (std::min)(static_cast<int>(box.right) + 3 * fontSize, static_cast<int>(rc.right));
                    h = (std::min)(static_cast<int>(box.bottom) + 2 * fontSize, static_cast<int>(rc.bottom));
                    top = (rc.bottom - h) / 2;
                }
                const bool changed = text != shown || !IsWindowVisible(wnd);
                shown = std::move(text);
                SetWindowPos(wnd, HWND_TOPMOST, corner.x + (rc.right - w) / 2, corner.y + top, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                if (changed) InvalidateRect(wnd, nullptr, FALSE);
                return 0;
            }
            if (msg == WM_PAINT) {
                PAINTSTRUCT ps;
                const HDC   dc = BeginPaint(wnd, &ps);
                RECT        r{};
                GetClientRect(wnd, &r);
                const HBRUSH back = CreateSolidBrush(RGB(20, 20, 24));
                FillRect(dc, &r, back);
                DeleteObject(back);
                const HFONT font = panel ? ResultsFont(fontSize)  // the results are a table: fixed width
                                         : CreateFontW(-(static_cast<int>(r.bottom) * 3 / 10), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                               CLEARTYPE_QUALITY, 0, L"Segoe UI");
                const HGDIOBJ before = SelectObject(dc, font);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(255, 210, 90));
                RECT box = r;
                DrawTextW(dc, shown.c_str(), -1, &box, DT_CENTER | DT_CALCRECT | DT_NOPREFIX);
                const int tw = box.right - box.left, th = box.bottom - box.top;
                box = { (r.right - tw) / 2, (r.bottom - th) / 2, (r.right + tw) / 2, (r.bottom + th) / 2 };
                DrawTextW(dc, shown.c_str(), -1, &box, (panel ? DT_LEFT : DT_CENTER) | DT_NOPREFIX);
                SelectObject(dc, before);
                DeleteObject(font);
                EndPaint(wnd, &ps);
                return 0;
            }
            return DefWindowProcW(wnd, msg, wp, lp);
        }

        void NoticeThread()
        {
            HMODULE self = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&NoticeProc), &self);
            WNDCLASSEXW wc{ sizeof(wc) };
            wc.lpfnWndProc = NoticeProc;
            wc.hInstance = self;
            wc.lpszClassName = L"StarlightBenchNotice";
            RegisterClassExW(&wc);
            const HWND wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                wc.lpszClassName, L"Starlight benchmark", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, self, nullptr);
            if (!wnd) return;
            SetLayeredWindowAttributes(wnd, 0, 225, LWA_ALPHA);
            SetTimer(wnd, 1, 100, nullptr);
            MSG m;
            while (GetMessageW(&m, nullptr, 0, 0) > 0) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
    }

    void Notice(const std::wstring& text, bool pictures)
    {
        {
            std::lock_guard lock(g_noticeLock);
            g_notice = text;
            g_noticePictures = pictures;
        }
        static std::once_flag once;
        if (!text.empty()) std::call_once(once, [] { std::thread(NoticeThread).detach(); });
    }

    void Results(const std::wstring& text)
    {
        {
            std::lock_guard lock(g_noticeLock);
            g_results = text;
        }
        // the thread exists: the banner was shown during the run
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
