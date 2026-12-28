#include "sr_photo_file.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
namespace srphotofile
{
namespace
{
    using Microsoft::WRL::ComPtr;
    struct Com // on whichever thread it is
    {
        HRESULT got = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        ~Com() { if (SUCCEEDED(got)) CoUninitialize(); }
    };
    ComPtr<IWICImagingFactory> factory() { ComPtr<IWICImagingFactory> f; CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)); return f; }
    Pixels out(IWICImagingFactory *f, IWICBitmapSource *from)
    {
        Pixels p; ComPtr<IWICFormatConverter> c; UINT w = 0, h = 0;
        if (FAILED(f->CreateFormatConverter(&c)) || FAILED(c->Initialize(from, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) || FAILED(c->GetSize(&w, &h))) return p;
        if (!w || !h || w > 4096u || h > 4096u) return p;
        std::vector<unsigned char> data(size_t(w) * h * 4u);
        if (FAILED(c->CopyPixels(nullptr, w * 4u, UINT(data.size()), data.data()))) return p;
        p.width = int(w); p.height = int(h); p.rgba = std::move(data); return p;
    }
    HWND game() // the window that the choice belongs to
    {
        HWND found = nullptr;
        EnumWindows([](HWND w, LPARAM to) -> BOOL { DWORD of = 0; GetWindowThreadProcessId(w, &of); if (of != GetCurrentProcessId() || !IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE; *reinterpret_cast<HWND *>(to) = w; return FALSE; }, reinterpret_cast<LPARAM>(&found));
        return found;
    }
}
bool ask(std::filesystem::path &file, bool &closed)
{
    closed = false; const Com com; ComPtr<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return false;
    const COMDLG_FILTERSPEC kinds[] = {{L"JPG, PNG, WEBP, HEIC, BMP", L"*.jpg;*.jpeg;*.jfif;*.png;*.webp;*.heic;*.heif;*.bmp;*.gif;*.tif;*.tiff"}};
    DWORD how = 0; d->GetOptions(&how); d->SetOptions(how | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT); d->SetFileTypes(1, kinds);
    ComPtr<IShellItem> pictures; if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_Pictures, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&pictures)))) d->SetDefaultFolder(pictures.Get());
    const HRESULT r = d->Show(game());
    if (r == HRESULT_FROM_WIN32(ERROR_CANCELLED)) { closed = true; return false; }
    ComPtr<IShellItem> one; PWSTR name = nullptr;
    if (FAILED(r) || FAILED(d->GetResult(&one)) || FAILED(one->GetDisplayName(SIGDN_FILESYSPATH, &name)) || !name) return false;
    file = name; CoTaskMemFree(name); return true;
}
Pixels read(const std::filesystem::path &file, int most)
{
    const Com com; const auto f = factory(); ComPtr<IWICBitmapDecoder> d; ComPtr<IWICBitmapFrameDecode> frame; UINT w = 0, h = 0;
    if (!f || FAILED(f->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) || FAILED(d->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h || w > 30000u || h > 30000u) return {};
    ComPtr<IWICBitmapSource> now = frame;
    if (const UINT longest = std::max(w, h); longest > UINT(most))
    {
        ComPtr<IWICBitmapScaler> s; const UINT nw = std::max(1u, UINT(uint64_t(w) * most / longest)), nh = std::max(1u, UINT(uint64_t(h) * most / longest));
        if (FAILED(f->CreateBitmapScaler(&s)) || FAILED(s->Initialize(now.Get(), nw, nh, WICBitmapInterpolationModeFant))) return {};
        now = s;
    }
    // A telephone keeps its pictures lying and only notes how they have to be turned.
    ComPtr<IWICMetadataQueryReader> notes; UINT16 lies = 1;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&notes)))
        for (const wchar_t *const where : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"})
        {
            PROPVARIANT v; PropVariantInit(&v); const bool there = SUCCEEDED(notes->GetMetadataByName(where, &v)) && v.vt == VT_UI2;
            if (there) lies = v.uiVal; PropVariantClear(&v); if (there) break;
        }
    const Pixels flat = out(f.Get(), now.Get()); // turned here: the turner of Windows would read the file again for every line
    if (!flat.good() || lies < 2u || lies > 8u) return flat;
    Pixels p; const bool side = lies >= 5u; p.width = side ? flat.height : flat.width; p.height = side ? flat.width : flat.height; p.rgba.resize(flat.rgba.size());
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
        {
            const int W = flat.width - 1, H = flat.height - 1; int fx = x, fy = y;
            switch (lies) { case 2: fx = W - x; break; case 3: fx = W - x; fy = H - y; break; case 4: fy = H - y; break; case 5: fx = y; fy = x; break; case 6: fx = y; fy = H - x; break; case 7: fx = W - y; fy = H - x; break; case 8: fx = W - y; fy = x; break; }
            std::memcpy(&p.rgba[(size_t(y) * p.width + x) * 4u], &flat.rgba[(size_t(fy) * flat.width + fx) * 4u], 4);
        }
    return p;
}
Pixels unpack(const unsigned char *data, size_t size, int side)
{
    const Com com; const auto f = factory(); ComPtr<IWICStream> s; ComPtr<IWICBitmapDecoder> d; ComPtr<IWICBitmapFrameDecode> frame; UINT w = 0, h = 0;
    if (!f || size < 4u || data[0] != 0xFFu || data[1] != 0xD8u || FAILED(f->CreateStream(&s)) || FAILED(s->InitializeFromMemory(const_cast<BYTE *>(data), DWORD(size)))) return {};
    if (FAILED(f->CreateDecoder(GUID_ContainerFormatJpeg, nullptr, &d)) || FAILED(d->Initialize(s.Get(), WICDecodeMetadataCacheOnDemand)) || FAILED(d->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || w != UINT(side) || h != UINT(side)) return {};
    return out(f.Get(), frame.Get());
}
std::vector<unsigned char> pack(const Pixels &p, float quality)
{
    if (!p.good()) return {};
    const Com com; const auto f = factory(); ComPtr<IStream> s; ComPtr<IWICBitmapEncoder> e; ComPtr<IWICBitmapFrameEncode> frame; ComPtr<IPropertyBag2> bag;
    if (!f || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &s)) || FAILED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &e)) || FAILED(e->Initialize(s.Get(), WICBitmapEncoderNoCache)) || FAILED(e->CreateNewFrame(&frame, &bag))) return {};
    PROPBAG2 what = {}; wchar_t name[] = L"ImageQuality"; what.pstrName = name; VARIANT v; VariantInit(&v); v.vt = VT_R4; v.fltVal = quality; bag->Write(1, &what, &v);
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR; std::vector<unsigned char> bgr(size_t(p.width) * p.height * 3u);
    for (size_t i = 0, n = size_t(p.width) * p.height; i < n; ++i) { bgr[i * 3] = p.rgba[i * 4 + 2]; bgr[i * 3 + 1] = p.rgba[i * 4 + 1]; bgr[i * 3 + 2] = p.rgba[i * 4]; }
    if (FAILED(frame->Initialize(bag.Get())) || FAILED(frame->SetSize(UINT(p.width), UINT(p.height))) || FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat24bppBGR
        || FAILED(frame->WritePixels(UINT(p.height), UINT(p.width) * 3u, UINT(bgr.size()), bgr.data())) || FAILED(frame->Commit()) || FAILED(e->Commit())) return {};
    HGLOBAL held = nullptr; STATSTG about = {}; if (FAILED(GetHGlobalFromStream(s.Get(), &held)) || FAILED(s->Stat(&about, STATFLAG_NONAME))) return {};
    std::vector<unsigned char> data(size_t(about.cbSize.QuadPart)); if (const void *const at = GlobalLock(held)) { std::memcpy(data.data(), at, data.size()); GlobalUnlock(held); } else data.clear();
    return data;
}
}
