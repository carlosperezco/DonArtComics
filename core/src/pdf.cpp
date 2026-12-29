#include "artcore/pdf.hpp"
#include <cmath>
namespace art {
namespace {
// Hasta "digits" decimales, sin ceros sobrantes y sin depender del idioma.
std::string fixed(double v, int digits) {
    double k = 1;
    for (int i = 0; i < digits; ++i) k *= 10;
    const long long n = static_cast<long long>(std::floor(std::fabs(v) * k + 0.5)), q = static_cast<long long>(k);
    std::string s = v < 0 && n ? "-" : "";
    s += std::to_string(n / q);
    if (n % q) {
        std::string f = std::to_string(n % q);
        f.insert(0, size_t(digits) - f.size(), '0');
        while (f.back() == '0') f.pop_back();
        s += "." + f;
    }
    return s;
}
std::string rgb(Color c) { return fixed(c.r / 255.0, 4) + " " + fixed(c.g / 255.0, 4) + " " + fixed(c.b / 255.0, 4); }
std::string text(const std::string& utf8) {  // UTF-16BE en hexadecimal
    static const char* hex = "0123456789ABCDEF";
    std::string o = "<FEFF";
    const auto unit = [&](unsigned u) { for (int s = 12; s >= 0; s -= 4) o += hex[u >> s & 15]; };
    for (const char32_t c : decodeUtf8(utf8)) {
        if (c > 0xFFFF) { const unsigned u = unsigned(c) - 0x10000; unit(0xD800 + (u >> 10 & 0x3FF)); unit(0xDC00 + (u & 0x3FF)); }
        else unit(unsigned(c));
    }
    return o + ">";
}
std::string ref(size_t id) { return std::to_string(id) + " 0 R"; }
}  // namespace

void PdfCanvas::number(double v) { out_ += fixed(v, 3); out_ += ' '; }
void PdfCanvas::color(Color c, const char* op) { out_ += rgb(c); out_ += ' '; out_ += op; out_ += '\n'; }
void PdfCanvas::path(const std::vector<Polyline>& ps, bool closed) {
    for (const Polyline& p : ps) {
        if (p.empty()) continue;
        point(p[0]); out_ += "m\n";
        for (size_t i = 1; i < p.size(); ++i) { point(p[i]); out_ += "l\n"; }
        if (closed) out_ += "h\n";
    }
}
void PdfCanvas::clip(const std::vector<Polyline>& p) { path(p, true); out_ += "W n\n"; }
void PdfCanvas::fill(const std::vector<CurvePath>& ps, Color c, double k, Point o, double trap) {
    if (ps.empty()) return;
    color(c, "rg");
    if (trap > 0) { color(c, "RG"); number(trap); out_ += "w 1 j\n"; }
    const auto at = [&](Point p) { point({o.x + p.x * k, o.y + p.y * k}); };
    for (const CurvePath& p : ps) {
        at(p.start); out_ += "m\n";
        for (const CurvePath::Segment& s : p.segments) {
            if (s.curve) { at(s.c1); at(s.c2); }
            at(s.end);
            out_ += s.curve ? "c\n" : "l\n";
        }
        out_ += "h\n";
    }
    out_ += trap > 0 ? "B*\n" : "f*\n";
}
void PdfCanvas::fill(const std::vector<Polyline>& p, Color c, bool evenOdd) { color(c, "rg"); path(p, true); out_ += evenOdd ? "f*\n" : "f\n"; }
void PdfCanvas::stroke(const std::vector<Polyline>& p, Color c, double width, bool closed) {
    color(c, "RG"); number(width); out_ += "w 1 j 1 J\n";
    path(p, closed);
    out_ += "S\n";
}
void PdfCanvas::gradient(double x, double y, double w, double h, Color a, Color b) {
    save();
    point({x, y}); number(w); number(h); out_ += "re W n /S" + std::to_string(shades_.size()) + " sh\n";
    restore();
    shades_.push_back({y, y + h, a, b});
}
void PdfCanvas::image(const Image& im, double x, double y, double w, double h, std::vector<uint8_t> alpha) {
    save();
    number(w); out_ += "0 0 "; number(-h); number(x); number(y + h);
    out_ += "cm /I" + std::to_string(pictures_.size()) + " Do\n";
    restore();
    pictures_.push_back({im, std::move(alpha), {}, 3});
}
void PdfCanvas::jpeg(const std::string& bytes, int pw, int ph, int channels, double x, double y, double w, double h) {
    Image size;
    size.width = pw; size.height = ph;
    image(size, x, y, w, h);
    pictures_.back().jpeg = bytes;
    pictures_.back().channels = channels;
}
void PdfCanvas::transform(double a, double b, double c, double d, double e, double f) {
    for (const double v : {a, b, c, d, e, f}) { out_ += fixed(v, 6); out_ += ' '; }
    out_ += "cm\n";
}
void PdfCanvas::opacity(double v) {
    out_ += "/A" + std::to_string(opacities_.size()) + " gs\n";
    opacities_.push_back(v);
}
void PdfCanvas::mask(int w, int h, std::vector<uint8_t> alpha, double x, double y, double mw, double mh) {
    out_ += "/M" + std::to_string(masks_.size()) + " gs\n";
    masks_.push_back({w, h, std::move(alpha), x, y, mw, mh});
}

PdfWriter::PdfWriter(std::string title, std::string author)
    : out_("%PDF-1.7\n%\xE2\xE3\xCF\xD3\n"), info_("<< /Title " + text(title) + " /Author " + text(author) + " >>") {
    offsets_.resize(2);  // 1 = catálogo, 2 = árbol de páginas
}
size_t PdfWriter::object(const std::string& body) {
    offsets_.push_back(out_.size());
    out_ += std::to_string(offsets_.size()) + " 0 obj\n" + body + "\nendobj\n";
    return offsets_.size();
}
size_t PdfWriter::stream(const std::string& dict, const std::string& data) {
    return object("<< " + dict + " /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "\nendstream");
}
size_t PdfWriter::picture(const Image& im, const std::vector<uint8_t>& alpha) {
    const std::string w = std::to_string(im.width);
    const std::string size = "/Type /XObject /Subtype /Image /Width " + w + " /Height " + std::to_string(im.height) + " /BitsPerComponent 8 /Filter /FlateDecode ";
    std::string mask;
    if (!alpha.empty())
        mask = " /SMask " + ref(stream(size + "/ColorSpace /DeviceGray", zlibCompress({reinterpret_cast<const char*>(alpha.data()), alpha.size()})));
    return stream(size + "/ColorSpace /DeviceRGB /DecodeParms << /Predictor 15 /Colors 3 /Columns " + w + " >>" + mask, pngRows(im));
}
void PdfWriter::addPage(const PdfCanvas& c, double w, double h, double bleed) {
    const double k = 72 / 25.4, W = (w + 2 * bleed) * k, H = (h + 2 * bleed) * k, b = bleed * k;
    std::string res = "<< /ProcSet [/PDF /ImageC]";
    if (!c.pictures_.empty()) {
        res += " /XObject <<";
        for (size_t i = 0; i < c.pictures_.size(); ++i) res += " /I" + std::to_string(i) + " " + ref(c.pictures_[i].jpeg.empty() ? picture(c.pictures_[i].im, c.pictures_[i].alpha)
            : stream("/Type /XObject /Subtype /Image /Width " + std::to_string(c.pictures_[i].im.width) + " /Height " + std::to_string(c.pictures_[i].im.height) +
                     " /BitsPerComponent 8 /Filter /DCTDecode /ColorSpace " + (c.pictures_[i].channels == 1 ? "/DeviceGray" : "/DeviceRGB"), c.pictures_[i].jpeg));
        res += " >>";
    }
    if (!c.shades_.empty()) {
        res += " /Shading <<";
        for (size_t i = 0; i < c.shades_.size(); ++i) {
            const auto& s = c.shades_[i];
            res += " /S" + std::to_string(i) + " << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 " + fixed(s.y0, 3) + " 0 " + fixed(s.y1, 3) +
                   "] /Extend [true true] /Function << /FunctionType 2 /Domain [0 1] /N 1 /C0 [" + rgb(s.a) + "] /C1 [" + rgb(s.b) + "] >> >>";
        }
        res += " >>";
    }
    if (!c.masks_.empty() || !c.opacities_.empty()) {
        res += " /ExtGState <<";
        for (size_t i = 0; i < c.opacities_.size(); ++i) res += " /A" + std::to_string(i) + " << /Type /ExtGState /ca " + fixed(c.opacities_[i], 4) + " >>";
        for (size_t i = 0; i < c.masks_.size(); ++i) {
            const auto& m = c.masks_[i];
            const size_t im = stream("/Type /XObject /Subtype /Image /Width " + std::to_string(m.w) + " /Height " + std::to_string(m.h) +
                                     " /BitsPerComponent 8 /ColorSpace /DeviceGray /Filter /FlateDecode", zlibCompress({reinterpret_cast<const char*>(m.alpha.data()), m.alpha.size()}));
            const size_t form = stream("/Type /XObject /Subtype /Form /BBox [" + fixed(m.x, 3) + " " + fixed(m.y, 3) + " " + fixed(m.x + m.mw, 3) + " " + fixed(m.y + m.mh, 3) +
                                       "] /Group << /S /Transparency /CS /DeviceGray >> /Resources << /XObject << /A " + ref(im) + " >> >>",
                                       "q " + fixed(m.mw, 3) + " 0 0 " + fixed(-m.mh, 3) + " " + fixed(m.x, 3) + " " + fixed(m.y + m.mh, 3) + " cm /A Do Q");
            res += " /M" + std::to_string(i) + " << /Type /ExtGState /SMask << /S /Luminosity /G " + ref(form) + " >> >>";
        }
        res += " >>";
    }
    res += " >>";
    const std::string body = fixed(k, 6) + " 0 0 " + fixed(-k, 6) + " " + fixed(b, 4) + " " + fixed(H - b, 4) + " cm\n" + c.out_;
    const size_t content = stream("/Filter /FlateDecode", zlibCompress(body));
    const auto box = [](double x0, double y0, double x1, double y1) { return "[" + fixed(x0, 4) + " " + fixed(y0, 4) + " " + fixed(x1, 4) + " " + fixed(y1, 4) + "]"; };
    pages_.push_back(object("<< /Type /Page /Parent 2 0 R /MediaBox " + box(0, 0, W, H) + " /TrimBox " + box(b, b, W - b, H - b) +
                            " /Resources " + res + " /Contents " + ref(content) + " >>"));
}
void PdfWriter::addPage(const Image& im, double w, double h, double bleed) {
    PdfCanvas c;
    c.image(im, -bleed, -bleed, w + 2 * bleed, h + 2 * bleed);
    addPage(c, w, h, bleed);
}
std::string PdfWriter::finish() {
    const size_t info = object(info_);
    offsets_[0] = out_.size();
    out_ += "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";
    offsets_[1] = out_.size();
    out_ += "2 0 obj\n<< /Type /Pages /Count " + std::to_string(pages_.size()) + " /Kids [";
    for (const size_t p : pages_) out_ += ref(p) + " ";
    out_ += "] >>\nendobj\n";
    const size_t xref = out_.size();
    out_ += "xref\n0 " + std::to_string(offsets_.size() + 1) + "\n0000000000 65535 f \n";
    for (const size_t o : offsets_) {
        const std::string n = std::to_string(o);
        out_ += std::string(n.size() < 10 ? 10 - n.size() : 0, '0') + n + " 00000 n \n";
    }
    out_ += "trailer\n<< /Size " + std::to_string(offsets_.size() + 1) + " /Root 1 0 R /Info " + ref(info) + " >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return std::move(out_);
}
}  // namespace art
