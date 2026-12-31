#pragma once
#include <appmodel.h>
#include <unknwn.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Microsoft.UI.Interop.h>
namespace tb{
namespace W=winrt;namespace UI=W::Microsoft::UI;namespace X=UI::Xaml;namespace C=X::Controls;namespace H=X::Hosting;
struct Framework{PWSTR id{};PACKAGEDEPENDENCY_CONTEXT ctx{};decltype(&RemovePackageDependency)rem{};decltype(&DeletePackageDependency)del{};
 HRESULT open(){auto k=GetModuleHandleW(L"kernelbase.dll");auto create=(decltype(&TryCreatePackageDependency))GetProcAddress(k,"TryCreatePackageDependency");auto add=(decltype(&AddPackageDependency))GetProcAddress(k,"AddPackageDependency");rem=(decltype(rem))GetProcAddress(k,"RemovePackageDependency");del=(decltype(del))GetProcAddress(k,"DeletePackageDependency");if(!create||!add||!rem||!del)return E_NOTIMPL;PACKAGE_VERSION min{};auto hr=create(nullptr,L"Microsoft.WindowsAppRuntime.1.8_8wekyb3d8bbwe",min,PackageDependencyProcessorArchitectures_X64,PackageDependencyLifetimeKind_Process,nullptr,CreatePackageDependencyOptions_None,&id);return FAILED(hr)?hr:add(id,0,AddPackageDependencyOptions_None,&ctx,nullptr);}
 ~Framework(){if(ctx&&rem)rem(ctx);if(id){if(del)del(id);HeapFree(GetProcessHeap(),0,id);}}};
struct App:X::ApplicationT<App,X::Markup::IXamlMetadataProvider>{X::Markup::IXamlType GetXamlType(W::Windows::UI::Xaml::Interop::TypeName const&n){return X::XamlTypeInfo::XamlControlsXamlMetaDataProvider{}.GetXamlType(n);}X::Markup::IXamlType GetXamlType(W::hstring const&n){return X::XamlTypeInfo::XamlControlsXamlMetaDataProvider{}.GetXamlType(n);}W::com_array<X::Markup::XmlnsDefinition> GetXmlnsDefinitions(){return X::XamlTypeInfo::XamlControlsXamlMetaDataProvider{}.GetXmlnsDefinitions();}};
inline C::TextBlock label(std::wstring_view s,double px){C::TextBlock b;b.Text(W::hstring{s});b.FontSize(px);return b;}
inline C::Button button(std::wstring_view s){C::Button b;b.Content(W::box_value(W::hstring{s}));return b;}
inline X::Media::SolidColorBrush brush(BYTE r,BYTE g,BYTE b,BYTE a=255){return X::Media::SolidColorBrush(W::Windows::UI::Color{a,r,g,b});}
}