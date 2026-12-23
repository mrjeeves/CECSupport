#include <initializer_list>
#include <windows.h>

extern "C" int WINAPI CecDockHeaderHeightAtDpi(int width, int height, UINT dpi);

extern "C" int WINAPI CecDockFooterHeightAtDpi(UINT dpi);

int main()
{
    // In this isolated build folder there is no sibling workspace image.
    for (auto dpi : {96, 144, 192})
    {
        if (CecDockHeaderHeightAtDpi(1080 * dpi / 96, 686 * dpi / 96, dpi) != 0)
            return 1;
        if (CecDockFooterHeightAtDpi(dpi) != 0)
            return 2;
    }
    return 0;
}
