// Exercise the real drawer in an isolated layout domain, with hidden windows.
// No Support startup, inventory reads, installation, launching or input.
#include "../src-tauri/dock/Support.cpp"
#include <cstdio>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #expr); return 1; } } while (0)

static cec::Dock* hidden(DWORD id, LPCWSTR title, UINT_PTR domain) {
    HWND root = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", title, WS_POPUP,
        0, 0, 980, 660, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!root || IsWindowVisible(root) || domain <= 1) return nullptr;
    if (id == 4) {
        auto icon = LoadImageW(nullptr, L"icon.ico", IMAGE_ICON, 32, 32, LR_LOADFROMFILE);
        if (!icon) return nullptr;
        SendMessageW(root, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    }
    auto dock = std::make_unique<cec::Dock>();
    if (!dock->attach(root, id, domain)) return nullptr;
    return dock.release(); // The parent subclass owns the dock until WM_NCDESTROY.
}

int main() {
    using namespace cec::market;
    const auto domain = cec::fresh();
    auto support = hidden(4, L"Critical Support", domain);
    CHECK(support && CecMarketplaceAttach(support->root));
    auto& tray = static_cast<Tray&>(*support->tray);
    CHECK(!tray.panel && !tray.open && !tray.job);
    CHECK(count == 3 && products[0].id == 4 && !products[0].upgrade);
    CHECK(products[1].id == 1 && products[2].id == 2);
    RECT area{};
    CHECK(CecDockArea(support->root, &area) && !area.left && !area.top);
    support->click(cec::handle);
    CHECK(tray.open && !support->shared() && tray.canSelect(0) && !tray.canInstall(0));
    CHECK(CecDockArea(support->root, &area) && area.left > 0 && !area.top);
    RECT panel{};
    GetWindowRect(tray.panel, &panel);
    MapWindowPoints(nullptr, support->root, reinterpret_cast<POINT*>(&panel), 2);
    CHECK(!panel.left && panel.right == area.left);
    {
        using namespace Gdiplus;
        Bitmap drawer(panel.right, panel.bottom, PixelFormat32bppRGB);
        {
            Graphics g(&drawer);
            HDC dc = g.GetHDC();
            tray.paint(dc);
            RECT handle{};
            GetWindowRect(support->bar, &handle);
            MapWindowPoints(nullptr, support->root, reinterpret_cast<POINT*>(&handle), 2);
            SetViewportOrgEx(dc, handle.left, handle.top, nullptr);
            support->paint(support->bar, dc);
            g.ReleaseHDC(dc);
        }
        CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        CHECK(drawer.Save(L"support-drawer.png", &png) == Ok);
    }
    for (int i = 1; i <= 2; ++i) {
        CHECK(tray.canInstall(i) && !tray.canSelect(i));
        CHECK(tray.hit({support->px(37), support->px(tray.topOf(i)+65)}) == Tray::first + i);
        CHECK(tray.hit({support->px(131), support->px(tray.topOf(i)+65)}) == Tray::learn + i);
        tray.action(Tray::learn + i);
        CHECK(tray.details == i);
        tray.action(Tray::learn + i);
        CHECK(tray.details == -1);
    }
    tray.action(Tray::closeId);
    CHECK(!tray.open && CecDockArea(support->root, &area) && !area.left);
    auto rgb = hidden(1, L"CriticalRGB", domain);
    CHECK(rgb);
    support->join(rgb->root);
    support->configure(0);
    CHECK(support->shared() && !support->tabs() && tray.hasOtherProducts());
    support->click(cec::handle);
    CHECK(tray.open && tray.canSelect(1) && !tray.canInstall(1) && tray.canInstall(2));
    CHECK(CecDockArea(support->root, &area) && area.left > 0 && !area.top);
    GetWindowRect(tray.panel, &panel);
    MapWindowPoints(nullptr, support->root, reinterpret_cast<POINT*>(&panel), 2);
    CHECK(!panel.left && panel.right == area.left);
    tray.action(Tray::closeId);
    support->configure(1);
    CHECK(support->tabs() && CecDockArea(support->root, &area) && !area.left && area.top > 0);
    support->click(cec::handle);
    CHECK(tray.open && CecDockArea(support->root, &area) && area.left > 0 && area.top > 0);
    tray.action(Tray::closeId);
    rgb->reconcile();
    CHECK(cec::get(rgb->root, cec::parked));
    CecDockUpdate(support->root, cec::staged);
    CHECK(cec::get(support->root, cec::updating) == cec::staged);
    auto selectPeer = [](cec::Dock* current, cec::Dock* next) {
        for (size_t i = 0; i < current->rows.size(); ++i) {
            if (current->rows[i].root != next->root) continue;
            current->click(cec::entry + int(i));
            next->reconcile();
            current->reconcile();
            return cec::get(current->root, cec::parked) && !cec::get(next->root, cec::parked);
        }
        return false;
    };
    CHECK(selectPeer(support, rgb));
    CHECK(selectPeer(rgb, support));
    // A local approval, tray Show and second launch all enter the same native
    // reveal path. Supply the notification directly without showing a HWND.
    for (int attempt = 0; attempt < 3; ++attempt) {
        CHECK(selectPeer(support, rgb));
        SendMessageW(support->root, WM_SHOWWINDOW, TRUE, 0);
        rgb->reconcile();
        CHECK(!cec::get(support->root, cec::parked));
        CHECK(cec::get(rgb->root, cec::parked));
        CHECK(support->same(rgb->root) && support->rows.size() == 2);
        CHECK(CecDockArea(support->root, &area) && area.top > 0);
    }
    CHECK(CecDockArea(support->root, &area) && !area.left && area.top > 0);
    CHECK(!IsWindowVisible(support->root) && !IsWindowVisible(rgb->root));
    auto icon = reinterpret_cast<HICON>(SendMessageW(support->root, WM_SETICON, ICON_BIG, 0));
    DestroyWindow(support->root);
    if (icon) DestroyIcon(icon);
    DestroyWindow(rgb->root);
    std::puts("Critical Support solo drawer, product states, Learn more, left grouping and top tabs passed.");
}
