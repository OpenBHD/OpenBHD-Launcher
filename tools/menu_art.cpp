// Render the same procedural artwork used in the Win32 launcher.
// Build with MinGW and link gdi32. Write a binary PPM to standard output.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <tuple>
#include <vector>
using std::vector;
#include "../launcher/menu.hpp"

int main() {
    if (_isatty(_fileno(stdout)) || _setmode(_fileno(stdout), _O_BINARY) == -1)
        return 1;
    HDC screen = GetDC(nullptr);
    HBITMAP art = backdrop(screen);
    BITMAP bmp{};
    if (!GetObject(art, sizeof(bmp), &bmp) || !bmp.bmBits)
        return 1;
    auto out = stdout;
    std::fprintf(out, "P6\n%d %d\n255\n", bmp.bmWidth, bmp.bmHeight);
    auto pixels = static_cast<const DWORD *>(bmp.bmBits);
    for (int i = 0; i < bmp.bmWidth * bmp.bmHeight; ++i) {
        std::fputc(GetBValue(pixels[i]), out);
        std::fputc(GetGValue(pixels[i]), out);
        std::fputc(GetRValue(pixels[i]), out);
    }
    DeleteObject(art);
    ReleaseDC(nullptr, screen);
    return std::fflush(out) != 0 || std::ferror(out);
}
