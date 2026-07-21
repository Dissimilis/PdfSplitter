#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <microsoft.ui.xaml.window.h>

#include <fpdfview.h>

#include <algorithm>
#include <coroutine>
#include <fstream>
#include <iterator>
#include <vector>

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace
{
    struct RenderedPage
    {
        int width = 0;
        int height = 0;
        std::vector<uint8_t> bgra;
    };

    // A blank white thumbnail; stands in for pages that fail to render so the
    // grid always has exactly one entry per PDF page (highlighting relies on this).
    RenderedPage BlankPage(int w, int h)
    {
        RenderedPage rp;
        rp.width = w;
        rp.height = h;
        rp.bgra.assign(static_cast<size_t>(w) * h * 4, 0xFF);
        return rp;
    }

    // RAII guards so PDFium handles are released even if an allocation throws.
    struct ScopedDoc
    {
        FPDF_DOCUMENT doc = nullptr;
        ~ScopedDoc() { if (doc) FPDF_CloseDocument(doc); }
        explicit operator bool() const { return doc != nullptr; }
    };
    struct ScopedPage
    {
        FPDF_PAGE page = nullptr;
        ~ScopedPage() { if (page) FPDF_ClosePage(page); }
        explicit operator bool() const { return page != nullptr; }
    };

    // Renders every page at targetWidth px wide — always exactly pageCount entries.
    // Call on a background thread only.
    std::vector<RenderedPage> RenderThumbnails(const std::filesystem::path& path,
                                               int targetWidth, std::string& error)
    {
        std::vector<RenderedPage> out;
        pdfsplit::EnsurePdfiumInitialized();

        std::ifstream f(path, std::ios::binary);
        if (!f) { error = "Cannot open file."; return out; }
        std::vector<char> bytes{std::istreambuf_iterator<char>(f),
                                std::istreambuf_iterator<char>()};

        // PDFium is not thread-safe; overlapping loads/extractions must serialize.
        const std::lock_guard lock(pdfsplit::PdfiumMutex());
        ScopedDoc doc{FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr)};
        if (!doc) { error = "Could not open the PDF."; return out; }

        const int count = FPDF_GetPageCount(doc.doc);
        const int fallbackH = targetWidth * 4 / 3;
        for (int i = 0; i < count; ++i)
        {
            ScopedPage page{FPDF_LoadPage(doc.doc, i)};
            if (!page)
            {
                out.push_back(BlankPage(targetWidth, fallbackH));
                continue;
            }
            const double pw = FPDF_GetPageWidthF(page.page);
            const double ph = FPDF_GetPageHeightF(page.page);
            const int w = targetWidth;
            // Clamp in floating point BEFORE the int cast: an absurd aspect ratio
            // would make the unclamped float-to-int conversion undefined behavior.
            const int h = (pw > 0 && ph > 0)
                              ? static_cast<int>(std::clamp(ph / pw * targetWidth, 1.0,
                                                            4.0 * targetWidth))
                              : fallbackH;

            RenderedPage rp;
            rp.width = w;
            rp.height = h;
            rp.bgra.resize(static_cast<size_t>(w) * h * 4);
            FPDF_BITMAP bmp =
                FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRA, rp.bgra.data(), w * 4);
            if (!bmp)
            {
                out.push_back(BlankPage(w, h));
                continue;
            }
            FPDFBitmap_FillRect(bmp, 0, 0, w, h, 0xFFFFFFFF);
            FPDF_RenderPageBitmap(bmp, page.page, 0, 0, w, h, 0, 0);
            FPDFBitmap_Destroy(bmp);
            out.push_back(std::move(rp));
        }
        return out;
    }

    // co_await this to hop onto the given DispatcherQueue (UI thread).
    auto ResumeForeground(winrt::Microsoft::UI::Dispatching::DispatcherQueue queue)
    {
        struct awaitable
        {
            winrt::Microsoft::UI::Dispatching::DispatcherQueue queue;
            bool await_ready() const noexcept { return false; }
            void await_suspend(std::coroutine_handle<> handle) const
            {
                // If the dispatcher is shutting down (window closed mid-operation),
                // TryEnqueue fails and the handle would never resume — destroy the
                // suspended coroutine so its frame (and window reference) unwind.
                if (!queue.TryEnqueue([handle] { handle.resume(); }))
                    handle.destroy();
            }
            void await_resume() const noexcept {}
        };
        return awaitable{ std::move(queue) };
    }
}

namespace winrt::PdfSplitterApp::implementation
{
    MainWindow::MainWindow()
    {
        InitializeComponent();
        Title(L"PDF Splitter");
        SetInitialWindowPlacement();
    }

    // ~70% of the monitor's work area, DPI-aware clamps, centered — so the app
    // opens at a sensible size on any resolution instead of the WinUI default.
    void MainWindow::SetInitialWindowPlacement()
    {
        auto appWindow = AppWindow();
        if (!appWindow) return;

        const auto area = Microsoft::UI::Windowing::DisplayArea::GetFromWindowId(
            appWindow.Id(), Microsoft::UI::Windowing::DisplayAreaFallback::Nearest);
        const auto work = area.WorkArea();

        double scale = 1.0;
        HWND hwnd{};
        if (auto native = this->try_as<::IWindowNative>();
            native && SUCCEEDED(native->get_WindowHandle(&hwnd)))
            scale = ::GetDpiForWindow(hwnd) / 96.0;

        const auto clampPx = [scale](double fraction, int32_t avail, int minDip, int maxDip) {
            return std::clamp(static_cast<int32_t>(avail * fraction),
                              std::min(avail, static_cast<int32_t>(minDip * scale)),
                              static_cast<int32_t>(maxDip * scale));
        };
        const int32_t w = clampPx(0.70, work.Width, 640, 1100);
        const int32_t h = clampPx(0.80, work.Height, 560, 950);

        appWindow.MoveAndResize({work.X + (work.Width - w) / 2,
                                 work.Y + (work.Height - h) / 2, w, h});
    }

    winrt::fire_and_forget MainWindow::OnOpenClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        try
        {
            // Win32 IFileOpenDialog instead of WinRT FileOpenPicker: the WinRT
            // picker fails with E_FAIL when the process runs elevated.
            HWND hwnd{};
            if (auto native = this->try_as<::IWindowNative>())
                winrt::check_hresult(native->get_WindowHandle(&hwnd));

            winrt::com_ptr<IFileOpenDialog> dialog;
            winrt::check_hresult(::CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                                    CLSCTX_INPROC_SERVER,
                                                    IID_PPV_ARGS(dialog.put())));
            static constexpr COMDLG_FILTERSPEC filter[] = {{L"PDF documents", L"*.pdf"}};
            winrt::check_hresult(dialog->SetFileTypes(1, filter));
            winrt::check_hresult(dialog->SetTitle(L"Open PDF"));

            const HRESULT hr = dialog->Show(hwnd);
            if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) co_return;
            winrt::check_hresult(hr);

            winrt::com_ptr<IShellItem> item;
            winrt::check_hresult(dialog->GetResult(item.put()));
            PWSTR psz{};
            winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH, &psz));
            std::filesystem::path path{psz};
            ::CoTaskMemFree(psz);

            LoadPdfAsync(std::move(path));
        }
        catch (winrt::hresult_error const& e)
        {
            // An unhandled exception in fire_and_forget terminates the process.
            StatusText().Text(e.message());
        }
        co_return;
    }

    void MainWindow::OnDragOver(
        Windows::Foundation::IInspectable const&, DragEventArgs const& e)
    {
        e.AcceptedOperation(
            Windows::ApplicationModel::DataTransfer::DataPackageOperation::Copy);
    }

    winrt::fire_and_forget MainWindow::OnDrop(
        Windows::Foundation::IInspectable const&, DragEventArgs const& e)
    {
        auto lifetime = get_strong();
        try
        {
            using Windows::ApplicationModel::DataTransfer::StandardDataFormats;
            if (!e.DataView().Contains(StandardDataFormats::StorageItems())) co_return;
            auto items = co_await e.DataView().GetStorageItemsAsync();
            for (auto const& item : items)
            {
                std::filesystem::path p{std::wstring{item.Path()}};
                if (_wcsicmp(p.extension().c_str(), L".pdf") == 0)
                {
                    LoadPdfAsync(p);
                    break;
                }
            }
        }
        catch (winrt::hresult_error const& e2)
        {
            StatusText().Text(e2.message());
        }
    }

    winrt::fire_and_forget MainWindow::LoadPdfAsync(std::filesystem::path path)
    {
        auto lifetime = get_strong();
        const uint32_t generation = ++m_loadGeneration;  // stale loads bail out below
        try
        {
            FileInfoText().Text(L"Loading…");
            ThumbGrid().Items().Clear();
            m_thumbBorders.clear();
            PagesBox().IsEnabled(false);
            SplitAllButton().IsEnabled(false);
            ExtractButton().IsEnabled(false);
            OpenFolderLink().Visibility(Visibility::Collapsed);
            StatusText().Text(L"");

            std::string error;
            int pageCount = 0;
            std::vector<RenderedPage> pages;

            auto dispatcher = DispatcherQueue();
            co_await winrt::resume_background();
            try
            {
                pageCount = pdfsplit::GetPdfPageCount(path, error);
                if (pageCount > 0) pages = RenderThumbnails(path, 140, error);
            }
            catch (std::exception const& e)
            {
                // Never let a background exception escape fire_and_forget (process
                // death); funnel it into the normal error path instead.
                error = e.what();
                pageCount = -1;
            }
            co_await ResumeForeground(dispatcher);

            if (generation != m_loadGeneration) co_return;  // superseded by newer open

            if (pageCount <= 0)
            {
                FileInfoText().Text(winrt::to_hstring(error));
                co_return;
            }
            if (static_cast<int>(pages.size()) != pageCount)
            {
                FileInfoText().Text(L"Failed to render page thumbnails.");
                co_return;
            }

            m_sourcePath = path;
            m_pageCount = pageCount;
            FileInfoText().Text(path.filename().wstring() + L" — " +
                                std::to_wstring(pageCount) + L" pages");

            using namespace Windows::Graphics::Imaging;
            using namespace Microsoft::UI::Xaml::Controls;
            using namespace Microsoft::UI::Xaml::Media::Imaging;

            for (size_t i = 0; i < pages.size(); ++i)
            {
                auto const& rp = pages[i];

                SoftwareBitmap bmp(BitmapPixelFormat::Bgra8, rp.width, rp.height,
                                   BitmapAlphaMode::Premultiplied);
                Windows::Storage::Streams::Buffer buffer(
                    static_cast<uint32_t>(rp.bgra.size()));
                memcpy(buffer.data(), rp.bgra.data(), rp.bgra.size());
                buffer.Length(static_cast<uint32_t>(rp.bgra.size()));
                bmp.CopyFromBuffer(buffer);

                SoftwareBitmapSource source;
                co_await source.SetBitmapAsync(bmp);
                // SetBitmapAsync yields to the message loop — another open may have
                // started meanwhile.
                if (generation != m_loadGeneration) co_return;

                Image img;
                img.Source(source);
                img.Width(rp.width);
                img.Height(rp.height);

                TextBlock label;
                label.Text(winrt::to_hstring(i + 1));
                label.HorizontalAlignment(HorizontalAlignment::Center);

                StackPanel panel;
                panel.Children().Append(img);
                panel.Children().Append(label);

                Border border;
                border.BorderThickness({2, 2, 2, 2});
                border.CornerRadius({4, 4, 4, 4});
                border.Padding({4, 4, 4, 4});
                border.BorderBrush(
                    Media::SolidColorBrush{Microsoft::UI::Colors::Transparent()});
                border.Child(panel);

                ThumbGrid().Items().Append(border);
                m_thumbBorders.push_back(border);
            }

            PagesBox().IsEnabled(true);
            SplitAllButton().IsEnabled(true);
            UpdateHighlights();
        }
        catch (winrt::hresult_error const& e)
        {
            FileInfoText().Text(e.message());
        }
    }

    void MainWindow::OnPagesTextChanged(
        Windows::Foundation::IInspectable const&,
        Controls::TextChangedEventArgs const&)
    {
        UpdateHighlights();
    }

    void MainWindow::OnSplitAllClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
    {
        if (m_pageCount <= 0) return;
        std::wstring text;
        for (int p = 1; p <= m_pageCount; ++p)
        {
            if (!text.empty()) text += L", ";
            text += std::to_wstring(p);
        }
        // Each page as its own group only splits when in separate-files mode.
        SeparateMode().IsChecked(true);
        PagesBox().Text(text);  // TextChanged fires UpdateHighlights
    }

    void MainWindow::UpdateHighlights()
    {
        using Microsoft::UI::Xaml::Media::SolidColorBrush;

        const std::string text = winrt::to_string(PagesBox().Text());
        const auto parsed = pdfsplit::ParsePageRanges(text, m_pageCount);

        m_groups.clear();
        if (parsed.ok())
        {
            m_groups = parsed.groups;
            ValidationText().Text(L"");
        }
        else
        {
            // Stay quiet while the box is empty; complain once the user typed.
            ValidationText().Text(text.empty() ? L"" : winrt::to_hstring(parsed.error));
        }
        ExtractButton().IsEnabled(parsed.ok() && m_pageCount > 0);

        std::vector<bool> selected(static_cast<size_t>(m_pageCount), false);
        for (auto const& g : m_groups)
            for (int p = g.first; p <= g.last; ++p)
                selected[static_cast<size_t>(p) - 1] = true;

        const SolidColorBrush accent{Microsoft::UI::Colors::CornflowerBlue()};
        const SolidColorBrush none{Microsoft::UI::Colors::Transparent()};
        for (size_t i = 0; i < m_thumbBorders.size(); ++i)
            m_thumbBorders[i].BorderBrush(
                i < selected.size() && selected[i] ? accent : none);
    }

    winrt::fire_and_forget MainWindow::OnExtractClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        // Tie this extraction to the currently loaded document: if the user opens
        // another PDF while we run, skip all UI updates on completion.
        const uint32_t generation = m_loadGeneration;
        try
        {
            const auto groups = m_groups;
            const auto source = m_sourcePath;
            const bool merge = MergeMode().IsChecked().Value();
            const auto outDir = source.parent_path() / "OutputPdfs";

            ExtractButton().IsEnabled(false);
            StatusText().Text(L"Extracting…");
            OpenFolderLink().Visibility(Visibility::Collapsed);

            pdfsplit::SplitResult result;
            auto dispatcher = DispatcherQueue();
            co_await winrt::resume_background();
            try
            {
                result = pdfsplit::SplitPdf(
                    source, groups,
                    merge ? pdfsplit::SplitMode::SingleFile
                          : pdfsplit::SplitMode::SeparateFiles,
                    outDir);
            }
            catch (std::exception const& e)
            {
                result.error = e.what();
            }
            co_await ResumeForeground(dispatcher);

            if (generation != m_loadGeneration) co_return;  // a different PDF is loaded now

            if (result.ok())
            {
                m_lastOutputDir = outDir;
                StatusText().Text(L"Created " +
                                  std::to_wstring(result.createdFiles.size()) +
                                  L" file(s) in OutputPdfs");
                OpenFolderLink().Visibility(Visibility::Visible);
            }
            else
            {
                StatusText().Text(winrt::to_hstring(result.error));
                if (!result.createdFiles.empty())
                {
                    // Partial extraction: some files exist — let the user get at them.
                    m_lastOutputDir = outDir;
                    OpenFolderLink().Visibility(Visibility::Visible);
                }
            }
            // Re-validate instead of blindly re-enabling: the range text and mode
            // stayed editable while the background split ran.
            UpdateHighlights();
        }
        catch (winrt::hresult_error const& e)
        {
            StatusText().Text(e.message());
            UpdateHighlights();
        }
    }

    void MainWindow::OnOpenFolderClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
    {
        if (m_lastOutputDir.empty()) return;
        const auto result = ShellExecuteW(nullptr, L"open", m_lastOutputDir.c_str(),
                                          nullptr, nullptr, SW_SHOWNORMAL);
        // ShellExecute returns a fake HINSTANCE; values <= 32 are error codes.
        if (reinterpret_cast<INT_PTR>(result) <= 32)
            StatusText().Text(L"Could not open the output folder (was it deleted?)");
    }
}
