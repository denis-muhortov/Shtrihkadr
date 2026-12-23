#include "pch.h"
#include "help_common.h"

#include <winrt/Windows.Storage.Streams.h>

#include <cwchar>
#include <filesystem>
#include <memory>

#include "../../core/base/text.h"
#include "../../engine/platform/shell.h"
#include "../model/app_controller.h"

#ifndef SK_VERSION
#define SK_VERSION 0.0.0
#endif
// Номер приходит из msbuild/Common.props без кавычек: экранирование в ключах компилятора ненадёжно.
#define SK_TEXT_OF(value) #value
#define SK_TEXT(value) SK_TEXT_OF(value)

namespace sk::help {
namespace {

namespace streams = winrt::Windows::Storage::Streams;
using namespace winrt::Microsoft::UI::Xaml::Controls;

std::filesystem::path brandFolder() {
    wchar_t path[1024]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path)) return {};
    return std::filesystem::path(path).parent_path() / L"assets" / L"brand";
}

std::wstring fileUri(const std::filesystem::path& file) {
    std::wstring uri = L"file:///";
    for (const wchar_t c : file.wstring()) {
        if (c == L'\\') uri += L'/';
        else if (c == L'%') uri += L"%25";
        else if (c == L'#') uri += L"%23";
        else uri += c;
    }
    return uri;
}

std::string hexColor(winrt::Windows::UI::Color color) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out = "#";
    for (const std::uint8_t part : {color.R, color.G, color.B}) {
        out += kDigits[part >> 4];
        out += kDigits[part & 0xF];
    }
    return out;
}

// Вызывается в фоновом потоке: SVG с подставленным цветом складывается в поток в памяти.
streams::InMemoryRandomAccessStream recolored(const std::filesystem::path& file, const std::string& color) {
    auto text = readFile(file, 1u << 20);
    if (!text) return nullptr;
    std::string svg = std::move(text).value();
    constexpr std::string_view kCurrent = "currentColor";
    for (auto at = svg.find(kCurrent); at != std::string::npos; at = svg.find(kCurrent, at + color.size()))
        svg.replace(at, kCurrent.size(), color);
    try {
        streams::InMemoryRandomAccessStream stream;
        streams::DataWriter writer(stream);
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(svg.data());
        writer.WriteBytes(winrt::array_view<const std::uint8_t>(bytes, bytes + svg.size()));
        writer.StoreAsync().get();
        writer.DetachStream();
        stream.Seek(0);
        return stream;
    } catch (winrt::hresult_error const&) {
        return nullptr;
    }
}

}  // namespace

std::wstring versionText() { return toWide(SK_TEXT(SK_VERSION)); }

std::wstring_view themedBrand(std::wstring_view light, std::wstring_view dark, std::wstring_view mono) {
    const AppState& state = app().state();
    if (state.highContrast) return mono;
    return state.darkTheme ? dark : light;
}

void showBrand(mux::Controls::Image const& image, std::wstring_view file, mux::FrameworkElement const& themed) {
    const auto path = brandFolder() / file;
    const bool mono = file.find(L"mono") != std::wstring_view::npos || file.starts_with(L"wordmark");
    if (!mono) {
        mux::Media::Imaging::SvgImageSource source;
        source.UriSource(winrt::Windows::Foundation::Uri{winrt::hstring{fileUri(path)}});
        image.Source(source);
        return;
    }
    const auto brush = ui::brush(themed, L"SkTextBrush").try_as<mux::Media::SolidColorBrush>();
    const std::string color = brush ? hexColor(brush.Color()) : std::string("#18332f");
    const auto stream = std::make_shared<streams::InMemoryRandomAccessStream>(nullptr);
    app().background([path, color, stream] { *stream = recolored(path, color); },
                     [stream, weak = winrt::make_weak(image)] {
                         const auto target = weak.get();
                         if (!target || !*stream) return;
                         mux::Media::Imaging::SvgImageSource source;
                         target.Source(source);
                         source.SetSourceAsync(*stream);
                     });
}

void confirm(mux::FrameworkElement const& root, std::wstring_view title, std::wstring_view text,
             std::wstring_view action, std::function<void()> yes) {
    if (!root.XamlRoot()) return;
    ContentDialog dialog;
    dialog.XamlRoot(root.XamlRoot());
    dialog.RequestedTheme(root.ActualTheme());
    dialog.Title(winrt::box_value(winrt::hstring{title}));
    dialog.Content(ui::text(text));
    dialog.PrimaryButtonText(winrt::hstring{action});
    dialog.CloseButtonText(L"Отмена");
    dialog.DefaultButton(ContentDialogButton::Close);
    try {
        dialog.ShowAsync().Completed([yes = std::move(yes)](auto const& operation, auto status) {
            if (status != winrt::Windows::Foundation::AsyncStatus::Completed) return;
            if (operation.GetResults() == ContentDialogResult::Primary) app().post(yes);
        });
    } catch (winrt::hresult_error const&) {
        // В окне уже открыт другой диалог: второй не нужен.
    }
}

}  // namespace sk::help
