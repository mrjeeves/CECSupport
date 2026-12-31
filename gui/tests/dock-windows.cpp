// Private fixture. No live domain, inventory, input, show, network, or updater operations.
#include "CECDock.cpp"
#include <cstdio>
#define CHECK(e)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(e))                                                                                                      \
        {                                                                                                              \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                                       \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)
static cec::Dock *host(int id, UINT_PTR domain)
{
    auto root = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", id == 3 ? L"AllMyStuff" : L"Critical Support", WS_POPUP, 0,
                                0, 1080, 686, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!root || domain <= 1 || IsWindowVisible(root))
        return nullptr;
    auto icon = id == 4 ? static_cast<HICON>(LoadImageW(nullptr, L"icon.ico", IMAGE_ICON, 32, 32, LR_LOADFROMFILE))
                        : CopyIcon(LoadIconW(nullptr, IDI_APPLICATION));
    if (!icon)
        return nullptr;
    SendMessageW(root, WM_SETICON, ICON_BIG, (LPARAM)icon);
    auto d = std::make_unique<cec::Dock>();
    if (!d->attach(root, id, domain) || (id == 4 && !CecMarketplaceAttach(root)))
        return nullptr;
    return d.release();
}
static void closeHost(cec::Dock *d)
{
    auto h = d->root;
    auto icon = (HICON)SendMessageW(h, WM_SETICON, ICON_BIG, 0);
    DestroyWindow(h);
    if (icon)
        DestroyIcon(icon);
}
int main()
{
    for (int id : {3, 4})
        for (int mode : {0, 2, 1})
            for (int scenario : {0, 1, 2})
            {
                auto domain = cec::fresh();
                auto a = host(id, domain), b = host(7 - id, domain);
                CHECK(a && b && a->ownIcon && b->ownIcon);
                RECT area{};
                CHECK(CecDockArea(a->root, &area) && !area.left && !area.top);
                a->configure(mode);
                a->join(b->root);
                b->reconcile();
                CHECK(a->shared() && b->shared() && cec::get(b->root, cec::parked));
                CHECK(a->groupedFrame && b->groupedFrame);
                CHECK(a->frameHit({2, 150}) == HTLEFT);
                CHECK(a->frameHit({a->body.right - 1, a->body.bottom - 1}) == HTBOTTOMRIGHT);
                for (UINT dpi : {96u, 120u, 144u, 192u})
                {
                    const int edge = MulDiv(6, dpi, 96);
                    CHECK(cec::Dock::resizeHit({edge - 1, 120}, 900, 600, dpi) == HTLEFT);
                    CHECK(!cec::Dock::resizeHit({edge, 120}, 900, 600, dpi));
                    CHECK(CecDockFooterHeightAtDpi(dpi) == MulDiv(38, dpi, 96));
                }
                CHECK(CecDockArea(a->root, &area));
                CHECK(mode == 1 ? (area.top > 0 && !area.left)
                                : (!area.top && area.left == a->px(mode == 2 ? 40 : 218)));
                CHECK(bool(a->tray) == (id == 4) && bool(b->tray) == (id == 3));
                CHECK(!IsWindowVisible(a->root) && !IsWindowVisible(b->root));
                for (int i = 0; i < 3; ++i)
                {
                    a->choose(b->root, false);
                    b->reconcile();
                    a->reconcile();
                    CHECK(cec::get(a->root, cec::parked));
                    // Only the native reveal notification. Never show or request desktop focus.
                    SendMessageW(a->root, WM_SHOWWINDOW, TRUE, 0);
                    b->reconcile();
                    CHECK(!cec::get(a->root, cec::parked) && cec::get(b->root, cec::parked) && a->same(b->root));
                }
                for (UINT state : {1, 0, 2, 3, 0, 2})
                {
                    CecDockUpdate(a->root, state);
                    CHECK(cec::get(a->root, cec::updating) == state);
                    CHECK(!cec::get(a->root, cec::offerKey) && !b->reserved(id));
                }
                if (scenario == 1)
                {
                    a->choose(b->root, false);
                    b->reconcile();
                    a->reconcile();
                    CHECK(cec::get(a->root, cec::parked));
                }
                CecDockUpdate(a->root, 4);
                CHECK(b->reserved(id));
                CHECK(b->showingSlot() == (scenario != 1));
                closeHost(a);
                b->reconcile();
                auto replacement = host(id, domain);
                CHECK(replacement && CecDockResuming(replacement->root));
                CHECK(!cec::get(replacement->root, cec::mark) && !IsWindowVisible(replacement->root));
                if (scenario == 2)
                {
                    for (int i = 0; i < int(b->rows.size()); ++i)
                        if (b->rows[i].root == b->root)
                            b->click(cec::entry + i);
                    CHECK(!b->showingSlot());
                }
                CecDockReady(replacement->root);
                b->reconcile();
                replacement->reconcile();
                CHECK(!CecDockResuming(replacement->root) && replacement->same(b->root) && !b->reserved(id));
                CHECK(!IsWindowVisible(replacement->root) && !IsWindowVisible(b->root));
                CHECK(bool(cec::get(replacement->root, cec::parked)) == (scenario != 0));
                replacement->leave();
                b->reconcile();
                CHECK(!replacement->shared() && !b->shared());
                closeHost(replacement);
                closeHost(b);
                std::printf(
                    "PASS host=%d mode=%d scenario=%d geometry, reveal, state changes, cancellation, restart, detach\n",
                    id, mode, scenario);
            }
}
