#include "pch.h"
#include "editor_controls.h"

#include "../model/app_controller.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

}  // namespace

std::wstring swatchName(std::uint32_t argb) {
    for (const SwatchColor& swatch : kSwatches)
        if (swatch.argb == argb) return swatch.name;
    return L"Свой цвет";
}

const wchar_t* maskKindName(MaskKind kind) {
    if (kind == MaskKind::Blur) return L"Размытие";
    return kind == MaskKind::Pixelate ? L"Мозаика" : L"Плашка";
}

Icon maskKindIcon(MaskKind kind) {
    if (kind == MaskKind::Blur) return Icon::Blur;
    return kind == MaskKind::Pixelate ? Icon::Pixelate : Icon::Mask;
}

muxc::Button editorButton(Icon icon, std::wstring_view title, std::wstring_view id, std::wstring_view keys,
                          std::function<void()> run) {
    muxc::Button button;
    button.Style(ui::style(L"SkIconButton"));
    button.Content(makeIcon(icon));
    ui::describeElement(button, title, keys);
    mux::Automation::AutomationProperties::SetAutomationId(button, hstring{id});
    button.Click([run = std::move(run)](auto&&, auto&&) { if (run) run(); });
    return button;
}

muxc::Primitives::ToggleButton editorToggle(Icon icon, std::wstring_view title, std::wstring_view id,
                                            std::function<void()> run) {
    muxc::Primitives::ToggleButton button;
    button.Style(ui::style(L"SkIconToggle"));
    button.Content(makeIcon(icon));
    ui::describeElement(button, title);
    mux::Automation::AutomationProperties::SetAutomationId(button, hstring{id});
    button.Click([run = std::move(run)](auto&&, auto&&) { if (run) run(); });
    return button;
}

muxc::Border editorDivider() {
    muxc::Border line;
    line.Style(ui::style(L"SkDivider"));
    return line;
}

void yieldFocus(muxc::Control const& from, bool stays, muxc::Control const& canvas) {
    if (stays || from.FocusState() == mux::FocusState::Unfocused) return;
    canvas.Focus(mux::FocusState::Programmatic);
}

muxc::ContentDialog confirmDialog(mux::FrameworkElement const& root, std::wstring_view title, std::wstring_view text,
                                  std::wstring_view primary, std::function<void(bool)> done) {
    muxc::ContentDialog dialog;
    dialog.XamlRoot(root.XamlRoot());
    dialog.RequestedTheme(root.ActualTheme());
    dialog.Title(winrt::box_value(hstring{title}));
    muxc::TextBlock body;
    body.Text(hstring{text});
    body.TextWrapping(mux::TextWrapping::Wrap);
    dialog.Content(body);
    dialog.PrimaryButtonText(hstring{primary});
    dialog.CloseButtonText(L"Отмена");
    dialog.DefaultButton(muxc::ContentDialogButton::Close);
    try {
        dialog.ShowAsync().Completed(
            [done = std::move(done)](auto&& result, winrt::Windows::Foundation::AsyncStatus status) {
                const bool yes = status == winrt::Windows::Foundation::AsyncStatus::Completed &&
                                 result.GetResults() == muxc::ContentDialogResult::Primary;
                // Ответ разбирается следующим сообщением: диалог к этому времени уже закрыт.
                app().post([done, yes] { done(yes); });
            });
    } catch (const winrt::hresult_error&) {
        return nullptr;
    }
    return dialog;
}

}  // namespace sk
