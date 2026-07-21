#pragma once
#include "MainWindow.g.h"

#include <pdfsplit/PageRangeParser.h>
#include <pdfsplit/PdfSplitService.h>

#include <filesystem>
#include <vector>

namespace winrt::PdfSplitterApp::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        // Loads a PDF passed on the command line ("Open with" support).
        void OpenFile(std::filesystem::path path) { LoadPdfAsync(std::move(path)); }

        winrt::fire_and_forget OnOpenClicked(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPagesTextChanged(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
        void OnSplitAllClicked(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        winrt::fire_and_forget OnExtractClicked(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnOpenFolderClicked(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDragOver(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::DragEventArgs const&);
        winrt::fire_and_forget OnDrop(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::DragEventArgs const&);

    private:
        winrt::fire_and_forget LoadPdfAsync(std::filesystem::path path);
        void UpdateHighlights();
        void SetInitialWindowPlacement();

        std::filesystem::path m_sourcePath;
        int m_pageCount = 0;
        uint32_t m_loadGeneration = 0;  // bumps on every LoadPdfAsync; stale loads bail out
        std::vector<pdfsplit::PageRange> m_groups;  // last valid parse
        std::vector<winrt::Microsoft::UI::Xaml::Controls::Border> m_thumbBorders;
        std::filesystem::path m_lastOutputDir;
    };
}

namespace winrt::PdfSplitterApp::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
