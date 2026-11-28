// macOS CI harness: prove that ImageIO can decode Kirikiri's WebP art.
//
// The real game stores backgrounds as "bgimage\<name>.png" and character
// sprites as "fgimage\<name>.tlg", but the bytes are extended WebP
// (RIFF/VP8X + ALPH + VP8). iOS 14+ ships a WebP ImageIO plugin; this
// harness runs the same ImageIO path on the macOS runner so a failure here
// means the iOS build would show blank backgrounds too.
//
// usage: webp_probe <file.webp> [...]
//        prints "<name>: <w>x<h> rgba=<yes|no> ok=<yes|no>" per file
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static bool probe(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) { std::printf("%s: cannot open\n", path); return false; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::vector<unsigned char> buf(static_cast<size_t>(len));
    size_t got = fread(buf.data(), 1, buf.size(), f);
    fclose(f);
    if (got != buf.size()) { std::printf("%s: short read\n", path); return false; }

    CFDataRef data = CFDataCreate(kCFAllocatorDefault, buf.data(),
                                  static_cast<CFIndex>(buf.size()));
    if (!data) { std::printf("%s: CFDataCreate failed\n", path); return false; }
    CGImageSourceRef src = CGImageSourceCreateWithData(data, NULL);
    if (!src) {
        std::printf("%s: CGImageSourceCreateWithData => NULL (no WebP decoder)\n", path);
        CFRelease(data);
        return false;
    }
    size_t count = CGImageSourceGetCount(src);
    CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    bool ok = (img != NULL);
    size_t w = 0, h = 0;
    bool alpha = false;
    if (ok) {
        w = CGImageGetWidth(img);
        h = CGImageGetHeight(img);
        CGImageAlphaInfo ai = CGImageGetAlphaInfo(img);
        alpha = (ai == kCGImageAlphaFirst || ai == kCGImageAlphaLast ||
                 ai == kCGImageAlphaPremultipliedFirst ||
                 ai == kCGImageAlphaPremultipliedLast);
        CGImageRelease(img);
    }
    const char* base = strrchr(path, '/');
    base = base ? base + 1 : path;
    std::printf("%s: frames=%zu ok=%s %zux%zu alpha=%s\n",
                base, count, ok ? "yes" : "no", w, h, alpha ? "yes" : "no");
    CFRelease(src);
    CFRelease(data);
    return ok;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: webp_probe <file> [...]\n"); return 2; }
    int good = 0;
    for (int i = 1; i < argc; ++i) if (probe(argv[i])) ++good;
    std::printf("decoded %d/%d\n", good, argc - 1);
    return good == argc - 1 ? 0 : 1;
}
