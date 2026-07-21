#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace winrt::PdfSplitterApp::implementation
{
    App::App()
    {
        InitializeComponent();
    }

    void App::OnLaunched(LaunchActivatedEventArgs const&)
    {
        window = make<MainWindow>();
        window.Activate();

        // "Open with" / command-line support: PdfSplitterApp.exe <file.pdf>
        int argc = 0;
        if (wchar_t** argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc))
        {
            if (argc > 1)
            {
                std::filesystem::path p{argv[1]};
                if (_wcsicmp(p.extension().c_str(), L".pdf") == 0)
                    winrt::get_self<MainWindow>(window.as<PdfSplitterApp::MainWindow>())
                        ->OpenFile(std::move(p));
            }
            ::LocalFree(argv);
        }
    }
}
